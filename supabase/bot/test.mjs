import {pathToFileURL} from "node:url"
import fs from "node:fs"
import assert from "node:assert/strict"
const {PGlite}=await import(pathToFileURL(process.argv[2]))
const db=new PGlite()
await db.exec("create role anon;create role authenticated;create role service_role;")
for(const file of ["../setup.sql.in","bot.sql","bot.sql"]) await db.exec(fs.readFileSync(file,"utf8"))
await db.exec("insert into public.bag_hits(device_id,event_id,received_at,card_uid,hit_number,peak_g,mass_kg,duration_ms) select device_id,gen_random_uuid(),now(),c,1,g,40,15 from bag_private.devices cross join (values ('AAAAAAAA',2),('BBBBBBBB',5)) t(c,g)")
const one=async sql=>(await db.query("select "+sql+" as x")).rows[0].x
for(const [id,card,g] of [[1,"AAAAAAAA",2],[2,"BBBBBBBB",5]]){
 const code=await one("bag_private.invite('"+card+"')")
 assert.equal((await one("public.bag_bot("+id+",'"+code+"')")).linked,true)
 assert.equal((await one("public.bag_bot(3,'"+code+"')")).linked,false)
 assert.equal(await one("bag_private.invite('"+card+"')"),null)
 const stats=await one("public.bag_bot("+id+",'')")
 assert.equal(stats.total,1)
 assert.equal(Number(stats.peak),g)
}
assert.deepEqual(await one("public.bag_bot(3,'')"),{})
console.log("PASS")

