const env = Deno.env
const format = h => `${Number(h.peak_g).toFixed(2)} g · ≈${Math.round(h.estimated_force_n)} Н · ${h.duration_ms} мс`
Deno.serve(async req => {
  const valid = (header,key) => !!env.get(key) && req.headers.get(header) === env.get(key)
  const push = valid("x-bag-hook","BAG_PUSH")
  if (!push && !valid("x-telegram-bot-api-secret-token","BAG_WEBHOOK"))
    return new Response("Forbidden",{status:403})
  const data = await req.json()
  const m = data.message
  if (!push && (m?.chat?.type !== "private" || !m.text || m.chat.id !== m.from?.id))
    return new Response("ok")
  const person = push ? data.person : m.from.id
  let text
  if (push) text = "🥊 Новый удар\n"+format(data.hit)
  else {
    const [cmd,claim=""] = m.text.trim().split(/\s+/)
    const key = env.get("SUPABASE_SERVICE_ROLE_KEY")
    const r = await fetch(env.get("SUPABASE_URL")+"/rest/v1/rpc/bag_bot",{
      method:"POST",headers:{apikey:key,Authorization:"Bearer "+key,"Content-Type":"application/json"},
      body:JSON.stringify({person,claim:cmd==="/start"?claim:""})
    })
    if (!r.ok) return new Response("Database unavailable",{status:503})
    const d = await r.json()
    const menu = "/last — последний удар\n/history — последние 10\n/stats — статистика"
    if ("linked" in d) text = d.linked ? "Карта привязана!\n"+menu : "Проверь код. Возможно, срок истёк или карта уже привязана."
    else if (!("total" in d)) text = "Для привязки открой личную ссылку от владельца груши."
    else if (!d.total) text = "Пока нет ударов."
    else if (cmd==="/stats") text = `Ударов за всё время — ${d.total}\nРасчётная сила в среднем ≈${d.avg} Н\nМаксимум ≈${d.best} Н\nПик ${Number(d.peak).toFixed(2)} g`
    else if (["/history","/last"].includes(cmd)) text = d.hits.slice(0,cmd==="/last"?1:10)
      .map(h=>new Date(h.received_at).toISOString().slice(0,16).replace("T"," ")+" UTC\n"+format(h)).join("\n\n")
    else text = menu
  }
  const sent = await fetch("https://api.telegram.org/bot"+env.get("BAG_TOKEN")+"/sendMessage",{
    method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify({chat_id:person,text})
  })
  return new Response("ok",{status:sent.ok?200:502})
})
