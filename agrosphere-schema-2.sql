-- AgroSphere: run this once in Supabase > SQL Editor.

-- 1) live: ONE row the device overwrites every ~5 s. The dashboard watches it in realtime.
create table if not exists public.live (
  id int primary key default 1 check (id = 1),
  soil real, temp real, hum real, lux real, water real,
  pump boolean default false, fan boolean default false,
  light boolean default false, mist boolean default false,
  mode text default 'auto',
  updated_at timestamptz default now()
);

-- 2) readings: history log (every 5 minutes and on events), used for the chart.
create table if not exists public.readings (
  id bigint generated always as identity primary key,
  created_at timestamptz default now(),
  soil real, temp real, hum real, lux real, water real,
  pump boolean, fan boolean, light boolean, mist boolean,
  mode text, event text
);
create index if not exists readings_created_idx on public.readings (created_at desc);

-- 3) config: thresholds edited on the dashboard, fetched by the ESP32.
create table if not exists public.config (
  id int primary key default 1 check (id = 1),
  data jsonb not null default '{"soilMin":35,"tempMax":30,"humMin":40,"humMax":80,"luxMin":1000,"luxMax":20000,"waterMin":20}',
  updated_at timestamptz default now()
);

-- 4) commands: manual switches pressed on the dashboard, polled by the ESP32.
create table if not exists public.commands (
  id bigint generated always as identity primary key,
  created_at timestamptz default now(),
  device text not null check (device in ('pump','fan','light','mist','auto')),
  state boolean not null default true,
  handled boolean not null default false
);

-- Server-side timestamps so clocks on the ESP32 do not matter.
create or replace function public.touch_updated_at() returns trigger
language plpgsql as $$ begin new.updated_at = now(); return new; end $$;
drop trigger if exists live_touch on public.live;
create trigger live_touch before insert or update on public.live
  for each row execute function public.touch_updated_at();
drop trigger if exists config_touch on public.config;
create trigger config_touch before insert or update on public.config
  for each row execute function public.touch_updated_at();

insert into public.live (id) values (1) on conflict do nothing;
insert into public.config (id) values (1) on conflict do nothing;

-- Table permissions for the anon role (the publishable/anon key uses this role).
-- Newer Supabase projects do not grant these automatically.
grant usage on schema public to anon;
grant select, insert, update on public.live     to anon;
grant select, insert         on public.readings to anon;
grant select, insert, update on public.config   to anon;
grant select, insert, update on public.commands to anon;
grant usage, select on all sequences in schema public to anon;

-- Row level security. These policies let anyone holding the anon key use the tables,
-- which is fine for a class demo. See the note in the chat about locking it down.
alter table public.live     enable row level security;
alter table public.readings enable row level security;
alter table public.config   enable row level security;
alter table public.commands enable row level security;

drop policy if exists "live select" on public.live;
create policy "live select" on public.live for select to anon using (true);
drop policy if exists "live insert" on public.live;
create policy "live insert" on public.live for insert to anon with check (true);
drop policy if exists "live update" on public.live;
create policy "live update" on public.live for update to anon using (true) with check (true);

drop policy if exists "readings select" on public.readings;
create policy "readings select" on public.readings for select to anon using (true);
drop policy if exists "readings insert" on public.readings;
create policy "readings insert" on public.readings for insert to anon with check (true);

drop policy if exists "config select" on public.config;
create policy "config select" on public.config for select to anon using (true);
drop policy if exists "config insert" on public.config;
create policy "config insert" on public.config for insert to anon with check (true);
drop policy if exists "config update" on public.config;
create policy "config update" on public.config for update to anon using (true) with check (true);

drop policy if exists "commands select" on public.commands;
create policy "commands select" on public.commands for select to anon using (true);
drop policy if exists "commands insert" on public.commands;
create policy "commands insert" on public.commands for insert to anon with check (true);
drop policy if exists "commands update" on public.commands;
create policy "commands update" on public.commands for update to anon using (true) with check (true);

-- Realtime: broadcast changes to the dashboard.
do $$
declare t text;
begin
  foreach t in array array['live','readings','config'] loop
    if not exists (select 1 from pg_publication_tables where pubname='supabase_realtime' and schemaname='public' and tablename=t) then
      execute format('alter publication supabase_realtime add table public.%I', t);
    end if;
  end loop;
end $$;
