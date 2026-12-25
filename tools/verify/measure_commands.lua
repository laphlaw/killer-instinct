-- Original command-selector observations, not special-move execution acceptance.
-- Windowed/default CPU, -nojoystick -debug -debugger none; startup debugscript: g.
-- Default mode changes no emulated memory, registers, code, RNG or cheats.
-- Opt-in KI_COMMAND_CONTROLLED=1 seeds ONLY the declared actor bytes at entry;
-- these separately labeled fixtures are not input-only acceptance.
-- Local MAME 0.289 API: share/doc/mame/luascript/ref-debugger.txt documents
-- command/consolelog/bpset; debugger/breakpoint.txt specifies pre-instruction
-- stops and printf;go. This uses the proven facing-store breakpoint approach,
-- not memory taps (earlier taps had alignment/empty-log limitations).
-- CSV scalars are decimal; event scalars and actor DWORDs are hexadecimal.
-- RETURN metadata is undefined on action=FFFFFFFF. Later calls after a special
-- dispatch are original-context observations, not independent full-match replay.
local machine=manager.machine
local cpu=machine.devices[':maincpu'];local space=cpu.spaces['program']
local debugger=assert(machine.debugger,'Command capture requires -debug')
local controlled=os.getenv('KI_COMMAND_CONTROLLED')=='1'
local eyedol=os.getenv('KI_COMMAND_EYEDOL')=='1'
local default_out=(os.getenv('ARCADE_REFERENCE_DIR') or 'arcade-reference')..'/native-macos/commands/'
local out=os.getenv('KI_COMMAND_OUT') or default_out
if controlled then assert(os.getenv('KI_COMMAND_OUT') and out:gsub('/+$','')~=default_out:gsub('/+$',''),'Controlled captures require a separate KI_COMMAND_OUT') end
local attack_names={'High Attack - Quick','High Attack - Medium','High Attack - Fierce','Low Attack - Quick','Low Attack - Medium','Low Attack - Fierce'}
local trials={
 {name='p1-normal',player=1,kind='normal'}, {name='p2-normal',player=2,kind='normal'},
 {name='p1-charge29',player=1,kind='charge',hold=29}, {name='p1-charge30',player=1,kind='charge',hold=30},
 {name='p2-motion',player=2,kind='motion'},
 {name='p1-release5',player=1,kind='release',hold=5}, {name='p1-release6',player=1,kind='release',hold=6},
 {name='p2-release5',player=2,kind='release',hold=5}, {name='p2-release6',player=2,kind='release',hold=6},
 {name='p1-release-press',player=1,kind='release-press',hold=6},
 {name='p2-release-press',player=2,kind='release-press',hold=6},
 {name='p1-charge-release5',player=1,kind='charge-release',hold=5},
 {name='p1-charge-release6',player=1,kind='charge-release',hold=6},
 {name='p2-motion-release5',player=2,kind='motion-release',hold=5},
 {name='p2-motion-release6',player=2,kind='motion-release',hold=6},
 {name='p1-mixed',player=1,kind='mixed'}, {name='p2-mixed',player=2,kind='mixed'},
 {name='p1-permitted-release-press',player=1,kind='permitted-release-press'},
}
if eyedol then
 assert(not controlled and os.getenv('KI_COMMAND_OUT') and os.getenv('KI_COMMAND_STATE'),'Eyedol requires isolated output and natural state')
 trials={{name='lp',player=1,kind='normal'},{name='lk-held',player=1,kind='eyedol-held-lk'}}
end
if controlled then trials={
 {name='p1-lp-gate1',player=1,kind='normal',seed_tick=20,gate=1},
 {name='p1-lp-gate129',player=1,kind='normal',seed_tick=20,gate=129},
 {name='p1-lp-gate8',player=1,kind='normal',seed_tick=20,gate=8},
 {name='p1-lp-gate136',player=1,kind='normal',seed_tick=20,gate=136},
 {name='p1-hp-gate64',player=1,kind='normal',attack=4,seed_tick=20,gate=64},
 {name='p1-hp-gate128',player=1,kind='normal',attack=4,seed_tick=20,gate=128},
 {name='p1-release-gate8-bypass',player=1,kind='charge-release',hold=6,seed_tick=48,gate=8,clear_flag4=true},
} end
local selected=os.getenv('KI_COMMAND_TRIAL')
if selected then local filtered={};for _,t in ipairs(trials) do if (','..selected..','):find(','..t.name..',',1,true) then filtered[#filtered+1]=t end end;trials=filtered end
assert(#trials>0,'No selected command trials')
local idx,n,warm=0,0,0
local csv,rings,events,raw_events
local previous_console={}
local context_pending=nil
local function emit(line)
 if raw_events then raw_events:write(line..'\n') end
 if line:match('^SELF ') or line:match('^OTHER ') then
  assert(not context_pending,'Incomplete prior context record');context_pending=line
 elseif context_pending then
  assert(line:match('^[%x ]+$'),'Unexpected debugger context continuation: '..line)
  context_pending=context_pending..' '..line
 else events:write(line..'\n');return end
 -- MAME wraps console output at 256 columns. Join its physical continuation
 -- lines into one logical record, retaining the original console separately.
 local payload=context_pending:match('^%u+ n=%x+ actor=%x+ (.*)$');local count=0
 for word in payload:gmatch('%S+') do assert(#word==8,'Bad context word');count=count+1 end
 assert(count<=64,'Oversize context record')
 if count==64 then events:write(context_pending..'\n');context_pending=nil end
end
-- consolelog is bounded. Drain each frame and retain overlap, rather than
-- indexing only by its length (which stops growing after buffer rollover).
local function drain()
 local current={};for i=1,#debugger.consolelog do current[i]=debugger.consolelog[i] end
 local overlap=math.min(#previous_console,#current)
 while overlap>0 do
  local same=true;for i=1,overlap do if previous_console[#previous_console-overlap+i]~=current[i] then same=false;break end end
  if same then break end;overlap=overlap-1
 end
 if events then for i=overlap+1,#current do emit(current[i]) end end
 previous_console=current
end
local function context_line(label,base)
 local format=label..' n=%X actor=%08X';local args={'temp0','fp&ffffffff'}
 for i=0,63 do format=format..' %08X';args[#args+1]=string.format('d@((%s+%x)&ffffffff)',base,i*4) end
 return 'printf "'..format..'",'..table.concat(args,',')
end
local function install()
 cpu.debug:bpclear()
 debugger:command('temp1=0')
 local self=context_line('SELF','fp')
 local other=context_line('OTHER','8808bd00-gp*100')
 local fields=' n=%X actor=%08X stance=%X pressed=%X release=%X cursor=%X word=%08X distance=%08X mode=%X finish=%X'
 local args='temp0,fp&ffffffff,a0,v1,t9,d@88087ae8,d@(88087280+gp*4),d@880861f4,w@88089f12,b@8808625e'
 for _,v in ipairs({{'88005c08','ENTER'},{'880037ac','PENDING'}}) do
  local observe='printf "'..v[2]..fields..'",'..args..';'..self..';'..other..';go'
  if controlled and v[2]=='ENTER' then
   local t=trials[idx];local cond=string.format('(temp0==%x&&gp==0&&temp1==0)',t.seed_tick)
   local seed=string.format('b@(fp+a8)=%x;b@(fp+a9)=7;',t.gate)
   if t.clear_flag4 then seed=seed..'b@(fp+2c)=b@(fp+2c)&fb;' end
   seed=seed..'temp1=1;printf "SEED n=%X actor=%08X gate=%X pending=%X flags=%X",temp0,fp&ffffffff,b@(fp+a8),b@(fp+a9),b@(fp+2c);'
   debugger:command('bpset '..v[1]..','..cond..',{'..seed..observe..'}')
   debugger:command('bpset '..v[1]..',!'..cond..',{'..observe..'}')
  else debugger:command('bpset '..v[1]..',1,{'..observe..'}') end
 end
 debugger:command('bpset 88005cd4,1,{printf "ATTEMPT n=%X actor=%08X result=%X candidate=%08X action=%X meta=%X",temp0,fp&ffffffff,t4,t3&ffffffff,a2&ffffffff,s4;go}')
 for _,v in ipairs({{'8800381c','ENTER'},{'880037b4','PENDING'}}) do
  debugger:command('bpset '..v[1]..',1,{printf "RETURN n=%X actor=%08X source='..v[2]..' action=%X meta=%X gate=%X pending=%X pending_meta=%X masks=%08X ff=%X",temp0,fp&ffffffff,a2&ffffffff,s4,b@(fp+a8),b@(fp+a9),b@(fp+ab),d@(fp+50),b@(fp+ff);go}')
 end
 drain()
end
local function input(values)
 for player=1,2 do
  local v=values[player];local prefix='P'..player..' ';local fields=machine.ioport.ports[':P'..player].fields
  for name,held in pairs({Left=v[1]==-1,Right=v[1]==1,Up=v[2]~=0,Down=v[3]~=0}) do fields[prefix..name]:set_value(held and 1 or 0) end
  for i,name in ipairs(attack_names) do fields[prefix..name]:set_value((v[4]&(1<<(i-1)))~=0 and 1 or 0) end
 end
end
local function next_trial()
 drain();assert(not context_pending,'Incomplete final context record')
 if csv then csv:close();rings:close();events:close();raw_events:close();csv=nil;rings=nil;events=nil;raw_events=nil end
 cpu.debug:bpclear();drain();idx=idx+1
 input({{0,0,0,0},{0,0,0,0}})
 if idx>#trials then machine:exit();return end
 machine:load(os.getenv('KI_COMMAND_STATE') or (os.getenv('ARCADE_REFERENCE_DIR') or 'arcade-reference')..'/mame/sta/kinst/glacius.sta');warm=3;n=0
 local stem=out..trials[idx].name
 csv=assert(io.open(stem..'.csv','w'));rings=assert(io.open(stem..'-rings.bin','wb'));events=assert(io.open(stem..'-events.log','w'));raw_events=assert(io.open(stem..'-console.log','w'))
 csv:write('n,p1_direction,p1_up,p1_down,p1_attack_mask,p2_direction,p2_up,p2_down,p2_attack_mask,history_offset,p1_input_word,p2_input_word'..(eyedol and ',port1,port2' or '')..'\n')
 events:write('TRIAL '..trials[idx].name..(controlled and ' controlled actor-byte seeds; NOT input-only acceptance' or ' input-only original')..'; n is preceding frame/input row; rings include initial prehistory\n')
end
emu.register_frame_done(function()
 if idx==0 then next_trial();return end
 if warm>0 then warm=warm-1;if warm==0 and not eyedol then install() end;return end
 drain()
 local t=trials[idx];local values={{0,0,0,0},{0,0,0,0}};local v=values[t.player]
 if t.kind=='normal' or t.kind=='mixed' then if n==(eyedol and 10 or 20) then v[4]=t.kind=='mixed' and 12 or (t.attack or 1) end
 elseif t.kind=='eyedol-held-lk' then if n>=10 and n<26 then v[4]=8 end
 elseif t.kind=='permitted-release-press' then
  if n>=20 and n<70 then v[4]=1 end
  if n==70 then v[4]=32 end
 elseif t.kind=='charge-release' then
  if n>=10 and n<40 then v[1]=-1 end
  if n>=40 and n<=42+t.hold then v[1]=1 end
  if n>=42 and n<42+t.hold then v[4]=1 end
 elseif t.kind=='motion-release' then
  if n>=10 and n<14 then v[3]=1 end
  if n>=12 and n<=16+t.hold then v[1]=1 end
  if n>=16 and n<16+t.hold then v[4]=1 end
 elseif t.kind=='charge' then
  if n>=10 and n<10+t.hold then v[1]=-1 end
  if n>=10+t.hold and n<=12+t.hold then v[1]=1 end
  if n==12+t.hold then v[4]=1 end
 elseif t.kind=='motion' then
  if n>=10 and n<14 then v[3]=1 end
  if n>=12 and n<=16 then v[1]=1 end
  if n==16 then v[4]=1 end
 else
  local release=t.player==1 and 40 or 16
  if t.player==1 then
   if n>=10 and n<40 then v[1]=-1 end
   if n>=40 and n<=42 then v[1]=1 end
  else
   if n>=10 and n<14 then v[3]=1 end
   if n>=12 and n<=16 then v[1]=1 end
  end
  if n>=release-t.hold and n<release then v[4]=1 end
  if t.kind=='release-press' and n==release then v[4]=32 end
 end
 local row={n};for _,v in ipairs(values) do for _,x in ipairs(v) do row[#row+1]=x end end
 row[#row+1]=space:read_u32(0x08087ae8)
 for p=0,1 do row[#row+1]=space:read_u32(0x08087280+p*4) end
 if eyedol then for p=1,2 do row[#row+1]=machine.ioport.ports[':P'..p]:read()&1023 end end
 csv:write(table.concat(row,',')..'\n')
 for p=0,1 do for i=0,255 do rings:write(string.pack('<I4',space:read_u32(0x080872e8+p*0x400+i*4))) end end
 -- Eyedol037bc calls the selector even with no edges. Install only after
 -- row0/rings exist; a warm-boundary call would inherit the prior trial's n.
 if eyedol and n==0 then install() end
 if n==100 then print('COMMAND_TRIAL_DONE '..t.name);next_trial();return end
 -- Debugger temporaries are host debugging state, not MIPS registers/RAM.
 debugger:command(string.format('temp0=%x',n));input(values);n=n+1
end)
