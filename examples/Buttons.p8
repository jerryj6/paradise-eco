pico-8 cartridge // http://www.pico-8.com
version 42
__lua__
function _draw()
  cls(1)
  print("button check",40,10,7)
  for i=0,5 do
    local x=34+(i%2)*58
    local y=36+flr(i/2)*32
    local c=13
    if btn(i) then c=11 end
    circfill(x,y,12,c)
  end
  print("l",32,34,7)
  print("r",90,34,7)
  print("u",32,66,7)
  print("d",90,66,7)
  print("o",32,98,7)
  print("x",90,98,7)
end
