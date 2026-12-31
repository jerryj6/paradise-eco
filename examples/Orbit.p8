pico-8 cartridge // http://www.pico-8.com
version 42
__lua__
function _init()
  x=20
  y=56
end
function _update()
  if btn(0) then x=max(4,x-2) end
  if btn(1) then x=min(123,x+2) end
  if btnp(4) then y=76-y+56 end
end
function _draw()
  cls(1)
  rectfill(5,24,122,104,13)
  circfill(x,y,4,10)
  print("orbit",54,8,7)
end
