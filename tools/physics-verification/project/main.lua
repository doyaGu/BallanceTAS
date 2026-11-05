-- The runner starts the installed Player from C:/Users/kakut/Games/Ballance/Bin.
local request_path = "../ModLoader/TAS/PhysicsParityRun/request.lua"
local function json_string(value)
  return '"' .. tostring(value):gsub('\\','\\\\'):gsub('"','\\"'):gsub('\n','\\n'):gsub('\r','\\r') .. '"'
end
function main()
  local request = dofile(request_path)
  local finished, finish_frame, finish_tick = false, -1, -1
  local validation_start_frame = -1
  local events = {}
  local warmup_finish_frames = {}
  local function remember(name)
    tas.on(name, function(event)
      local frame = tas.record.get_current_frame()
      events[#events+1] = {name=name,frame=frame,sector=event.sector or -1}
      if name == "level_finish" then
        finished,finish_frame,finish_tick = true,frame,event.tick
      end
    end)
  end
  for _, name in ipairs({"start_level","post_checkpoint_reached","ball_off","dead","level_finish"}) do remember(name) end
  local ok, reason = xpcall(function()
    local function play_record(options, record, level)
      local armed, why = tas.project.play(record or request.record,options)
      assert(armed,why)
      local loaded = false
      for tick=1,1200 do
        loaded = tas.level.load(level or request.level)
        if loaded then break end
        tas.wait_ticks(1)
      end
      assert(loaded,"could not enter the requested level")
      local was_playing = false
      for tick=1,request.max_ticks do
        local playing = tas.record.is_playing()
        if playing and not was_playing and options.validate then
          validation_start_frame = tas.record.get_current_frame()
          if not tas.validation.is_active() then
            local started, why = tas.validation.start(options.reference)
            assert(started,why)
          end
        end
        was_playing = was_playing or playing
        if was_playing and not playing then break end
        tas.wait_ticks(1)
      end
      assert(was_playing,"record did not start")
      if options.validate then assert(validation_start_frame == 0,"validation did not start at record frame zero") end
      assert(not tas.record.is_playing(),"record exceeded max_ticks")
      if options.validate and tas.validation.is_active() then
        local report, why = tas.validation.stop()
        assert(report,why)
      end
    end
    for replay=1,request.warmup_runs do
      finished,finish_frame,finish_tick = false,-1,-1
      play_record({validate=false},request.warmup_record,request.warmup_level)
      warmup_finish_frames[#warmup_finish_frames+1] = finish_frame
      tas.log("PhysicsParityRun warmup completed " .. tostring(replay))
      local menu = tas.menu.get_current()
      local left, why
      if menu == "main" then
        left = true
      elseif menu == "dead" or menu == "end" then
        left, why = tas.menu.click_button("main")
      else
        left, why = tas.level.exit_to_menu()
      end
      assert(left,why)
      local at_menu = false
      for tick=1,1200 do
        at_menu = tas.menu.get_current() == "main"
        if at_menu then break end
        tas.wait_ticks(1)
      end
      assert(at_menu,"warmup did not return to the main menu")
    end
    finished,finish_frame,finish_tick = false,-1,-1
    events = {}
    local options = {validate=true,exact=true}
    if request.reference then options.reference=request.reference end
    play_record(options)
    assert(finished,"record ended without a real level_finish event")
  end,debug.traceback)
  local report = tas.validation.get_report() or {}
  if ok and request.reference and report.identical ~= true then
    ok,reason = false,"exact validation diverged at frame " .. tostring(report.first_divergence_frame)
  end
  local output = assert(io.open(request.result,"w"))
  output:write('{"ok":',tostring(ok),',"finished":',tostring(finished),
    ',"finish_frame":',finish_frame,',"finish_tick":',finish_tick,
    ',"live_frames":',report.live_frames or 0,
    ',"validation_start_frame":',validation_start_frame,
    ',"identical":',tostring(report.identical or false),',"warmup_runs":',request.warmup_runs,
    ',"dump":',json_string(report.dump_path or ""),
    ',"validation_report":',json_string(report.report_path or ""),
    ',"reason":',json_string(ok and "" or reason),
    ',"warmup_finish_frames":[',table.concat(warmup_finish_frames,','),'],"events":[')
  for i,event in ipairs(events) do
    if i>1 then output:write(',') end
    output:write('{"name":',json_string(event.name),',"frame":',event.frame,',"sector":',event.sector,'}')
  end
  output:write(']}\n')
  output:close()
  tas.log("PhysicsParityRun RESULT " .. (ok and "PASS" or "FAIL"))
end
