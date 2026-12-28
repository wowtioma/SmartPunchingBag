begin;
create table if not exists bag_private.owners(
 uid text primary key, tg bigint unique, code uuid unique, expires timestamptz);
create or replace function bag_private.invite(card text) returns uuid
language sql as $$
 insert into bag_private.owners(uid,code,expires)
 select distinct card_uid,gen_random_uuid(),now()+interval '10 minutes'
 from (select card_uid from public.bag_hits where card_uid=upper(replace(card,' ','')) limit 1) h
 on conflict(uid) do update set code=excluded.code,expires=excluded.expires
 where owners.tg is null returning code
$$;
create or replace function public.bag_bot(person bigint, claim text)
returns jsonb language plpgsql security definer set search_path='' as $$
declare card text;
begin
 if claim<>'' then
  update bag_private.owners set tg=person,code=null,expires=null
   where code::text=claim and expires>now() and tg is null
   and not exists(select from bag_private.owners where tg=person);
  return jsonb_build_object('linked',found);
 end if;
 select uid into card from bag_private.owners where tg=person;
 if card is null then return '{}'::jsonb; end if;
 return (select jsonb_build_object('total',count(*),'best',max(estimated_force_n),
 'avg',round(avg(estimated_force_n),1),'peak',max(peak_g),
 'hits',(select jsonb_agg(h order by received_at desc) from
 (select received_at,peak_g,estimated_force_n,duration_ms from public.bag_hits
 where card_uid=card order by received_at desc limit 10) h))
 from public.bag_hits where card_uid=card);
end $$;
revoke all on function public.bag_bot(bigint,text) from public,anon,authenticated;
grant execute on function public.bag_bot(bigint,text) to service_role;
commit;
