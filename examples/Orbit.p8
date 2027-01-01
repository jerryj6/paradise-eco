pico-8 cartridge // http://www.pico-8.com
version 42
__lua__
function _init()
 angle=0
 r=49
 goal=49
 g=0.25
 score=0
end
function _update()
 angle=angle+0.006
 if btn(0) then angle=angle-0.004 end
 if btn(1) then angle=angle+0.006 end
 if btnp(4) then r=87-r end
 angle=angle%1
 if r==goal and abs(angle-g)<0.03 then
  score=score+1
  g=(g+0.375)%1
  goal=87-goal
 end
end
function _draw()
 cls(1)
 for i=1,34 do
  pset(i*43%127,i*i*7%101+13,13)
 end
 for i=0,31 do
  a=cos(i/32)
  b=sin(i/32)
  pset(64+49*a,64+49*b,6)
  pset(64+38*a,64+38*b,13)
 end
 circfill(64,64,24,2)
 circfill(62,61,21,14)
 circfill(58,57,15,15)
 circfill(51,52,4,7)
 for i=-31,31 do
  y=67-i/4
  rectfill(64+i,y,64+i,y+2,9)
  pset(64+i,y,10)
 end
 x=64+goal*cos(g)
 y=64+goal*sin(g)
 circfill(x,y,4,9)
 rectfill(x-5,y,x+5,y,10)
 rectfill(x,y-5,x,y+5,10)
 x=64+r*cos(angle)
 y=64+r*sin(angle)
 circfill(x,y,5,12)
 circfill(x,y,3,7)
 circfill(x,y,1,1)
 print("ORBIT",5,4,14)
 print(score,32,4,10)
 print("DIAL SPEED   O SWITCH",16,119,7)
end
