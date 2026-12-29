import { execFileSync } from 'node:child_process';
const {chromium}=await import(process.env.PLAYWRIGHT_MODULE||'playwright-core');
import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
const pageFile=readFileSync(new URL('../main/index.html',import.meta.url),'utf8');
const sample=execFileSync('ffmpeg',['-v','error','-f','lavfi','-i','testsrc=size=640x420:rate=1','-frames:v','1','-threads','1','-c:v','mjpeg','-f','image2pipe','pipe:1']);
const browser=await chromium.launch({executablePath:process.env.CHROMIUM||'/usr/bin/chromium',headless:true,args:['--no-sandbox']});
try{
for(const width of [390,1280]){
 const p=await browser.newPage({viewport:{width,height:850}});
 let connected=false;const calls=[],errors=[];
 p.on('pageerror',e=>errors.push(e.message));
 await p.route('https://board.test/**',async r=>{
  const path=new URL(r.request().url()).pathname;
  if(path==='/')return r.fulfill({body:pageFile,contentType:'text/html; charset=utf-8'});
  if(path==='/api/status')return r.fulfill({json:{ble:connected?'ready':'advertising',cast:connected?'streaming':'idle',info:2,checks:1,setup:0,age_ms:12,width:640,height:420,input10:50,output10:50,seq:7,bytes:connected?12:0,queue:0,rx:56,reports:0,decoded:56,decode_ms:60,lost:0,delay_ms:69,errors:0}});
  if(path==='/api/mouse'){
    assert.equal(r.request().headers()['x-stamp-mouse'],'1');
    calls.push(r.request().postDataJSON());
    return r.fulfill({json:{ok:true}});
  }
  if(path==='/snapshot.jpg')return r.fulfill({body:sample,contentType:'image/jpeg'});
  return r.fulfill({status:404});
 });
 await p.goto('https://board.test/');
 await p.waitForFunction(()=>document.querySelector('#ble').innerText.includes('等待配对'));
 assert(await p.locator('#left').isDisabled());
 assert.match(await p.locator('#stats').innerText(),/局域网测试 1 次.*设备信息查询 2 次.*投屏协商请求 0 次/);
 assert(await p.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));

 connected=true;await p.waitForSelector('#frame:visible',{timeout:4000});
 assert.match(await p.locator('#stats').innerText(),/已收 56 帧/);
 assert.equal(calls.length,0);await p.click('#left');await p.click('#down');await p.click('#drag');
 const b=await p.locator('#pad').boundingBox();
 await p.mouse.move(b.x+50,b.y+60);await p.mouse.down();await p.mouse.move(b.x+66,b.y+50);await p.mouse.up();
 await p.waitForTimeout(350);assert.deepEqual(calls,[{click:1},{wheel:-2},{buttons:1},{dx:19,dy:-12,buttons:1},{buttons:0}]);
 connected=false;await p.waitForSelector('#frame',{state:'hidden',timeout:3000});assert(await p.locator('#left').isDisabled());
 assert.deepEqual(errors,[]);console.log(width,'PASS',calls.length);await p.close();
}
for(const width of [390,1280]){
 const p=await browser.newPage({viewport:{width,height:850}});
 p.setDefaultTimeout(6000);
 const commands=[],errors=[],events=[],acks=[];
 const ip='192.168.1.42',ticket='1'.repeat(32),session='2'.repeat(32);
 let paused=false;
 p.on('pageerror',e=>errors.push(e.message));
 await p.routeWebSocket('ws://'+ip+':8081/input',ws=>{
  let auth=false;
  ws.onMessage(data=>{
   if(!auth){assert.equal(data,session);auth=true;ws.send('ready');return}
   if(data==='ping'){ws.send('pong');return}
   commands.push([...data]);
   if(paused)acks.push(()=>ws.send('ok'));else ws.send('ok');
  });
 });
 await p.route('**/*',async r=>{
  const req=r.request(),url=new URL(req.url()),path=url.pathname,h=req.headers();
  if(path==='/')return r.fulfill({body:pageFile,contentType:'text/html; charset=utf-8'});
  if(path==='/favicon.ico')return r.fulfill({status:404});
  events.push(path);
  if(path==='/api/lan'){
   assert.equal(url.protocol,'https:');assert.equal(h['x-stamp-lan'],'1');
   return r.fulfill({json:{ip,ticket}});
  }
  if(path==='/api/claim'){
   assert.equal(h['x-stamp-ticket'],ticket);
   return r.fulfill({json:{session,seconds:1800}});
  }
  if(url.protocol==='http:')assert.equal(h['x-stamp-session'],session);
  if(path==='/api/status')return r.fulfill({json:{ble:'ready',cast:'streaming',width:332,height:720,input10:47,output10:47,seq:13,bytes:100,queue:0,rx:12,reports:0,decoded:12,decode_ms:30,age_ms:40,lost:0,delay_ms:30,errors:0}});
  if(path==='/snapshot.jpg')return r.fulfill({body:sample,contentType:'image/jpeg'});
  if(path==='/api/leave')return r.fulfill({json:{ok:true}});
  throw Error(path);
 });
 await p.goto('http://'+ip+'/');
 await p.waitForSelector('#gate:visible');
 assert.equal(await p.locator('#owner').getAttribute('href'),'https://app.esphub.ai/devices');
 assert.deepEqual(events,[]);
 assert.equal(await p.locator('#content').isVisible(),false);
 await p.goto('https://board.test/');
 await p.waitForSelector('#frame:visible');
 assert.match(await p.locator('#probeIntro').textContent(),/局域网直连/);
 await p.click('#direct');
 await p.waitForURL(u=>u.hostname===ip&&u.hash==='');
 await p.waitForFunction(()=>document.querySelector('#latency').innerText.includes('ms'));
 await p.waitForSelector('#frame:visible');
 assert.equal(await p.evaluate(()=>location.hash),'');
 assert.equal(await p.locator('#probeAddr').textContent(),'http://'+ip+'/probe');
 assert.equal(events.filter(s=>s==='/api/claim').length,1);
 assert(await p.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
 assert.equal(commands.length,0);
 await p.click('#left');await p.click('#down');await p.click('#drag');
 const b=await p.locator('#pad').boundingBox();
 await p.mouse.move(b.x+50,b.y+60);await p.mouse.down();await p.mouse.move(b.x+66,b.y+50);await p.mouse.up();
 await p.waitForTimeout(160);
 assert.deepEqual(commands,[[0,0,0,0,1],[0,0,254,0,0],[0,0,0,1,0],[19,244,0,1,0],[0,0,0,0,0]]);
 paused=true;
 await p.evaluate(()=>{for(let i=0;i<6;i++)push({dx:100,dy:-100,buttons:0})});
 await p.waitForTimeout(200);
 assert.equal(acks.length,4);
 paused=false;acks.forEach(f=>f());await p.waitForTimeout(150);
 assert.deepEqual(commands.slice(5),Array(6).fill([100,156,0,0,0]));
 assert(!events.includes('/api/mouse'));
 await p.click('#direct');
 await p.waitForFunction(()=>document.querySelector('#reason').innerText.includes('已结束'));
 assert(events.includes('/api/leave'));assert(!await p.locator('#frame').isVisible());
 assert.deepEqual(errors,[]);
 console.log(width,'direct PASS: gate, grant, auth, preview, clicks, drag, pipelining, revoke');
 await p.close();
}
}finally{await browser.close()}
