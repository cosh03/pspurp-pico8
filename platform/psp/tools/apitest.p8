pico-8 cartridge // http://www.pico-8.com
version 41
__lua__
-- fake-08 psp api test
function r(s) printh(s, "results") add(out, s) end
out = {}
function _init()
  printh("", "results", true)
  reload(0x4300, 0, 1)
  local n = peek(0x4300)
  r("runs before: "..n)
  poke(0x4300, (n + 1) % 256)
  cstore(0, 0x4300, 1)
  reload(0x4301, 0, 1)
  r("rom now: "..peek(0x4301))
  local m0 = stat(0)
  big = {}
  for i = 1, 4000 do big[i] = {i} end
  local m1 = stat(0)
  r("mem "..m0.." -> "..m1)
  printh("clip me", "@clip")
  r("clip: "..stat(4))
  local t = ls()
  r("ls: "..(t and #t or "nil").." "..(t and t[1] or ""))
  r("ls bad: "..tostr(ls("../..")))
  poke(0x4400, ord("s"), ord("e"), ord("r"), 10)
  r("serial: "..serial(0x805, 0x4400, 4).." "..serial(0x807, 0x4400, 4).." "..serial(0x804, 0x4400, 4))
  r("fps "..stat(7).." "..stat(8))
end
f = 0
function _update60()
  f += 1
  if f == 30 then
    local c0 = stat(1)
    local x = 0
    for i = 1, 3000 do x += i end
    r("cpu "..c0.." -> "..stat(1))
  end
  if f == 40 then extcmd("screen") r("screen done") end
  if f == 50 then
    r("before stop")
    stop("halt here")
    r("resumed after stop")
  end
end
function _draw()
  cls(1)
  for i, s in ipairs(out) do print(s, 1, (i - 1) * 7, 7) end
  if (f > 50) print("frame "..f, 1, 120, 10)
end
