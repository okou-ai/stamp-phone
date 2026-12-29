// Two local Chromium pages. No external network, physical mouse or iPhone.
import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
const {chromium}=await import(process.env.PLAYWRIGHT_MODULE||'playwright-core');
const read=name=>readFileSync(new URL('../main/'+name+'.html',import.meta.url),'utf8');
const html=read('index'),probe=read('probe');
const b=await chromium.launch({executablePath:process.env.CHROMIUM||'/usr/bin/chromium',headless:true,args:['--no-sandbox']});
try{
const mobile=await b.newPage({screen:{width:393,height:852},viewport:{width:393,height:664},hasTouch:true,isMobile:true});
await mobile.route('**/*',r=>r.fulfill({body:probe,contentType:'text/html; charset=utf-8'}));
await mobile.goto('http://phone.test/probe');
const renderer=await b.newPage();
async function shot(w,h,withPage=false){
 const image=withPage?(await mobile.screenshot({type:'png'})).toString('base64'):null;
 const jpg=await renderer.evaluate(async({w,h,image})=>{
  const c=document.createElement('canvas');c.width=w+(w*h%8?2:0);c.height=h;
  const ctx=c.getContext('2d');ctx.fillStyle='#111';ctx.fillRect(0,0,w,h);
  if(image){const i=new Image();i.src='data:image/png;base64,'+image;await i.decode();
   ctx.drawImage(i,0,88/852*h,w,664/852*h)}
  return c.toDataURL('image/jpeg',.66).split(',')[1];
 },{w,h,image});
 return Buffer.from(jpg,'base64');
}
for(const direct of [false,true]){
 const p=await b.newPage({viewport:{width:direct?1280:390,height:860},hasTouch:true});
 const ticket='b'.repeat(32),key='a'.repeat(32),errors=[],taps=[];
 let stream=4,seq=2,reports=18,w=332,h=720,touch=233,tick=22000,mode='normal',jpg=await shot(w,h);
 const delivered=[],refusals=new Set();
 let mixed=false,heartbeat=false,pulseAt=0;
 p.on('pageerror',e=>errors.push(e.message));p.on('dialog',d=>d.accept());
 await p.routeWebSocket('**/input',ws=>ws.onMessage(data=>{
  if(data===key)ws.send('ready');else if(data==='ping')ws.send('pong');else errors.push('unexpected mouse input');
 }));
 await p.route('**/*',async r=>{
  const req=r.request(),url=new URL(req.url()),path=url.pathname,headers=req.headers();
  if(path==='/')return r.fulfill({body:html,contentType:'text/html; charset=utf-8'});
  if(path==='/favicon.ico')return r.fulfill({status:404});
  if(path==='/api/claim')return r.fulfill({json:{session:key}});
  if(direct&&headers['x-stamp-session']!==key)errors.push('missing session');
  if(heartbeat&&path==='/api/status'&&Date.now()-pulseAt>=420){seq++;pulseAt=Date.now()}
  if(path==='/api/status')return r.fulfill({json:{stream,cast:'streaming',seq,reports,age_ms:30,ble:'ready',touch,tick:tick+=100,width:w,height:h,bytes:jpg.length,queue:0,rx:seq,decoded:seq,delay_ms:22,decode_ms:21,errors:0,lost:0,input10:45,output10:45}});
  if(path==='/snapshot.jpg')return r.fulfill({body:jpg,contentType:'image/jpeg',headers:{'X-Stamp-Frame':stream+'-'+seq}});
  if(path!=='/api/tap'){errors.push(path);return r.fulfill({status:403})}
  const a=req.postDataJSON();taps.push(a);
  if(a.stream!==stream||a.width!==w||a.height!==h||headers['x-stamp-touch']!=='1'||a.reports!==reports||a.seq>seq||a.seq<seq-2||a.touch!==touch||!a.tick||Object.keys(a).length!==10)errors.push({a,stream,seq,w,h,touch,reports});
  if(mode==='reject')return r.fulfill({status:409});
  if(mode==='unknown')return r.abort();
  if(mode==='measure'){
   const step=delivered.length;
   if([16,35,75].includes(step)&&!refusals.has(step)){
    if(step===16)assert.equal(reports,78);
    refusals.add(step);
    return r.fulfill({status:409,json:{ok:false,sent:false,seq:a.seq,reason:step===16?'queue':step===35?'frame':'tick'}});
   }
   await mobile.touchscreen.tap(a.x*393/10000,a.y*852/10000-88);
   delivered.push([a.x,a.y]);
   const fresh=await shot(w,h,true);
   if(step===15||step===48){
    // A compressed/incomplete intermediate frame must never send a tap.
    mixed=true;
    jpg=await shot(w,h,false);seq++;
    const count=taps.length;
    setTimeout(()=>{if(count!==taps.length)errors.push('tap on unknown screen');jpg=fresh;seq++;mixed=false},520);
   }else{jpg=fresh;seq++}
   if(step===38){
    // Safari received the finger, but the HTTP reply got lost.
    reports+=3;return r.abort();
   }
  }
  reports+=3;return r.fulfill({json:{ok:true,reports}});
 });
 await p.goto(direct?'http://192.168.1.42/#'+ticket:'https://board.test/');
 async function ready(){
  await p.waitForFunction(()=>!aim,null,{timeout:5000});
  await p.waitForFunction(([seq,reports])=>shown?.seq>=seq&&shown?.reports===reports&&mirror.complete&&!aim&&(!direct||wsReady),[seq,reports],{timeout:5000});
 }
 await ready();
 async function point(dx,dy){
  const box=await p.locator('#frame').boundingBox(),scale=Math.min(box.width/(w+(w*h%8?2:0)),box.height/h);
  return [box.x+box.width/2+scale*((dx-.5)*w-(w*h%8?1:0)),box.y+box.height/2+scale*(dy-.5)*h];
 }
 const click=(...args)=>direct?p.mouse.click(...args):p.touchscreen.tap(...args);
 await p.locator('#probe').click();assert.equal(taps.length,0);
 const rect=await p.locator('#frame').boundingBox();await click(rect.x+5,rect.y+rect.height/2);
 const [x,y]=await point(.25,.86);
 assert.equal(await p.evaluate(([x,y])=>document.elementFromPoint(x,y)?.id,[x,y]),"frame");
 await p.mouse.move(x,y);await p.mouse.down();await p.mouse.move(x+50,y);await p.mouse.up();
 assert.equal(taps.length,0);
 await click(x,y);await ready();
 assert.equal(taps.length,1);assert(Math.abs(taps[0].x-2500)<55&&Math.abs(taps[0].y-8600)<35);assert.equal(taps[0].rotation,0);
 touch=0;await p.waitForFunction(()=>!touch);await click(...await point(.5,.5));assert.equal(taps.length,1);
 touch=234;await p.waitForFunction(()=>touch===234);
 await p.mouse.move(x,y);await p.mouse.down();touch++;await p.waitForFunction(()=>touch===235);await p.mouse.up();
 assert.equal(taps.length,1);
 jpg=await shot(1094,718);w=1094;h=718;stream++;seq++;await ready();
 await click(...await point(.5,.5));assert.equal(taps.length,1);
 for(const rot of [90,270]){
  await p.selectOption('#turn',String(rot));
  await click(...await point(.75,.25));await ready();
  const a=taps.at(-1);assert.equal(a.rotation,rot);assert(Math.abs(a.x-7500)<50&&Math.abs(a.y-2500)<50);
 }
 assert.equal(taps.length,3);
 for(const failure of ['reject','unknown']){
  mode=failure;const n=taps.length;
  await click(...await point(.5,.5));await p.waitForTimeout(320);assert.equal(taps.length,n+1);
 }
 assert.deepEqual(errors,[]);
 console.log(direct?'LAN':'cloud','PASS: no probe without marker, margins, drags, portrait, missing subscription, reconnect, padding, both rotations, no replay');
 if(direct){
  jpg=await shot(332,720,true);w=332;h=720;stream++;seq++;await ready();
  assert.equal(await p.evaluate(()=>readMark().code),0);
  mode='freeze';heartbeat=true;
  await p.click('#probe');
  await p.waitForFunction(()=>run?.pending);
  await p.keyboard.press('Escape');await p.waitForFunction(()=>!run);await ready();
  assert.equal(taps.length,6);assert.match(await p.innerText('#probeTitle'),/已暂停/);
  await p.click('#probe');await p.waitForTimeout(250);
  assert.equal(taps.length,6);assert.match(await p.innerText('#probeDetail'),/不会重复/);
  // The operator refreshes the phone page. A new ID allows a new reference.
  await mobile.reload();jpg=await shot(w,h,true);seq++;
  await p.waitForFunction(()=>available()&&readMark()?.id!==checkpoint.id&&readMark()?.code===0);
  mode='measure';await p.click('#probe');
  await p.waitForFunction(()=>run?.count>=41||!run,null,{timeout:65000});
  assert.equal(await p.evaluate(()=>!!run),true,await p.innerText('#probeLog'));
  await p.keyboard.press('Escape');
  await p.waitForFunction(()=>!run);await p.waitForTimeout(450);
  assert.match(await p.innerText('#probeTitle'),/已暂停/);
  assert.equal(await p.innerText('#probe'),'继续测试');
  const n=delivered.length;
  await p.waitForTimeout(5600);
  assert.match(await mobile.innerText('#title'),/等待电脑继续/);
  assert.equal(delivered.length,n);
  await p.click('#probe');
  await p.waitForFunction(()=>!run,null,{timeout:80000});
  const msg=await p.innerText('#tapStatus'),result=await mobile.innerText('main');
  console.log(msg,result,await p.innerText('#probeLog'));
  assert.match(msg,/100 点已收到/);assert.match(result,/100 点完成/);
  assert.equal(delivered.length,101);assert.equal(refusals.size,3);
  assert.equal(new Set(delivered.slice(1).map(t=>t.join('-'))).size,100);
  assert.equal(taps.length,6+101+3);assert.equal(mixed,false);assert.deepEqual(errors,[]);
  console.log('PASS: 15/100 stall at 78 reports, blocked frames, two blank frames, lost HTTP reply, Escape, safe resume, 101 unique actuations');
 }
 await p.close();
}
}finally{await b.close()}
