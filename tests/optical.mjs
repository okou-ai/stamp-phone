// Check the exact probe DOM and controller decoder after two lossy encoders.
// Uses local synthetic pages only. No connected devices or personal frames.
import {readFileSync,mkdtempSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {execFileSync} from 'node:child_process';
import assert from 'node:assert/strict';
const {chromium}=await import(process.env.PLAYWRIGHT_MODULE||'playwright-core');
const read=name=>readFileSync(new URL('../main/'+name+'.html',import.meta.url),'utf8');
const ui=read('index'),src=ui.slice(ui.indexOf('const reader='),ui.indexOf('function target('));
const dir=mkdtempSync(join(tmpdir(),'p4-optical-'));
const browser=await chromium.launch({executablePath:process.env.CHROMIUM||'/usr/bin/chromium',headless:true,args:['--no-sandbox']});
try{
 const p=await browser.newPage({screen:{width:393,height:852},viewport:{width:393,height:664},isMobile:true,hasTouch:true});
 await p.setContent(read('probe'));
 const id=await p.evaluate(()=>pageId);
 for(let n=0;n<=101;n++){
  await p.evaluate(i=>{paint(i);el('metric').textContent=Math.max(0,i-1)+' / 100'},n);
  await p.screenshot({path:join(dir,n+'.png')});
 }
 const ff=(...args)=>execFileSync('ffmpeg',['-loglevel','error','-threads','2',...args],{cwd:dir});
 ff('-framerate','5','-i','%d.png','-vf','format=rgb24,pad=393:852:0:62,scale=332:720,format=yuv420p','-c:v','libx264','-threads','2','-crf','29','-tune','zerolatency','test.h264');
 ff('-i','test.h264','-pix_fmt','yuvj422p','-q:v','7','-start_number','0','%d.jpg');
 const view=await browser.newPage();
 await view.evaluate(script=>{
  window.decode=new Function('shown','mirror',script+';return readMark()');
 },src);
 for(let n=0;n<=101;n++){
  const result=await view.evaluate(async jpg=>{
   const img=new Image();img.src='data:image/jpeg;base64,'+jpg;
   await img.decode();return window.decode({width:332,height:720},img);
  },readFileSync(join(dir,n+'.jpg')).toString('base64'));
  assert.deepEqual(result,{code:n,id});
 }
 console.log('PASS 102/102 progress and page markers, 62 pt inset, 332x720 H.264 CRF 29 and JPEG 4:2:2');
}finally{await browser.close()}
