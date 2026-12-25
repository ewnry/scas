 'use strict';
const {chromium}=require('./login-runtime/node_modules/playwright');
const crypto=require('crypto');
const fs=require('node:fs');
function totp(secret, now=Date.now()) {
 const alphabet='ABCDEFGHIJKLMNOPQRSTUVWXYZ234567';let bits='',bytes=[];
 for(const c of secret.toUpperCase().replace(/[\s=-]/g,'')){const n=alphabet.indexOf(c);if(n<0)throw Error('Invalid TOTP secret');bits+=n.toString(2).padStart(5,'0');}
 for(let i=0;i+8<=bits.length;i+=8)bytes.push(parseInt(bits.slice(i,i+8),2));
 if(bytes.length<10)throw Error('Invalid TOTP secret');
 const counter=Buffer.alloc(8);counter.writeBigUInt64BE(BigInt(Math.floor(now/30000)));
 const hash=crypto.createHmac('sha1',Buffer.from(bytes)).update(counter).digest();const offset=hash[19]&15;
 return ((hash.readUInt32BE(offset)&0x7fffffff)%1000000).toString().padStart(6,'0');
}

async function detectStep(page) {
 return page.evaluate(()=>{
  const inputs=[...document.querySelectorAll('input')];
  const visible=input=>!input.disabled&&input.getClientRects().length>0&&getComputedStyle(input).visibility!=='hidden'&&input.type!=='hidden';
  const path=location.pathname;
  const active=inputs.filter(visible);
  const manual=input=>{
   const action=input.form?.getAttribute('action')||'';
   return /(?:phone|sms|email[-_/]?(?:verification|verify|otp)|verify[-_/]?email)/i.test(action+' '+path)||input.autocomplete==='tel'||input.type==='tel'&&input.maxLength!==6;
  };
  if(active.some(manual))return {kind:'manual'};
  const challenge=input=>{
   const action=input.form?.getAttribute('action')||'';
   const route=action+' '+path;
   return /(?:mfa(?:[-_/]challenge)?|totp|authenticator)(?:[\s/?#]|$)/i.test(route);
  };
  for(const input of active){
   const form=input.form;
   const verify=form?.querySelector('button[type="submit"][name="intent"][value="verify"],input[type="submit"][name="intent"][value="verify"]');
   const otp=input.autocomplete==='one-time-code'||/^(?:totp|otp|code)$/i.test(input.name);
   const numeric=input.inputMode==='numeric'||input.type==='number'||input.type==='tel'||/\\d|0-9/.test(input.pattern);
   if(input.maxLength!==1&&challenge(input)&&otp&&(input.maxLength===6||numeric||verify))return {kind:'totp',indexes:[inputs.indexOf(input)],formIndex:[...document.forms].indexOf(form)};
  }
  const digits=active.filter(input=>challenge(input)&&input.maxLength===1&&(input.inputMode==='numeric'||input.autocomplete==='one-time-code'));
  if(digits.length===6&&digits.every(input=>input.form===digits[0].form))return {kind:'totp',indexes:digits.map(input=>inputs.indexOf(input)),formIndex:[...document.forms].indexOf(digits[0].form)};
  for(const type of ['password','email']){
   const input=active.find(input=>type==='password'?input.type==='password':input.type==='email'||['username','email'].includes(input.name));
   if(input)return {kind:type,indexes:[inputs.indexOf(input)],formIndex:[...document.forms].indexOf(input.form)};
  }
  return {kind:'wait'};
 });
}
async function hasCaptcha(page) {
 const challenge = 'iframe[src*="captcha" i], iframe[src*="challenges.cloudflare.com" i], iframe[src*="arkoselabs" i], iframe[title*="challenge" i], #challenge-form, .cf-turnstile, .h-captcha, .g-recaptcha';
 return page.locator(challenge).filter({visible:true}).count().then(count=>count>0);
}
async function fillStep(page,data,attempted) {
 if(await hasCaptcha(page))return 'wait';
 const step=await detectStep(page);
 if(step.kind==='manual')return 'manual';
 if(step.kind==='wait'||step.kind==='totp'&&!data.secret)return 'wait';
 const key=page.url()+'|'+step.kind;if(attempted.has(key))return 'wait';
 let value=step.kind==='email'?data.email:step.kind==='password'?data.password:null;
 if(step.kind==='totp'){
  const remaining=30000-Date.now()%30000;
  if(remaining<4000)await new Promise(resolve=>setTimeout(resolve,remaining+150));
  value=totp(data.secret);
 }
 const previousUrl=page.url();
 const form=step.formIndex>=0?page.locator('form').nth(step.formIndex):null;
 for(let i=0;i<step.indexes.length;i++){
  if(await hasCaptcha(page)||page.url()!==previousUrl)return 'wait';
  await page.locator('input').nth(step.indexes[i]).fill(step.indexes.length===1?value:value[i],{timeout:1500});
 }
 value='';
 if(page.url()!==previousUrl||await hasCaptcha(page))return step.kind;
 const submit=form?.locator('button[type=submit],input[type=submit],button:not([type])').filter({visible:true}).first();
 const hasSubmit=submit&&await submit.count();
 if(await hasCaptcha(page)||page.url()!==previousUrl)return 'wait';
 if(hasSubmit)await submit.click({timeout:1500});
 else await page.locator('input').nth(step.indexes.at(-1)).press('Enter',{timeout:1500});
 attempted.add(key);
 return step.kind;
}
async function run(testPayload) {
 let input='';if (!testPayload) for await(const chunk of process.stdin){input+=chunk;if(input.length>16384)throw Error('Input too large');}
 const data=testPayload || JSON.parse(input);input='';
 const freehand=data.target==='freehand'?await require('./freehand-login.cjs').beginLogin(data):null;
 if(freehand)data.url=freehand.url;
 const url=new URL(data.url);
 if(url.protocol!=='https:'||!['auth.openai.com','chatgpt.com'].includes(url.hostname))throw Error('Invalid login origin');
 if(data.secret)totp(data.secret);
 const options={executablePath:require('path').join(__dirname,'browser','chrome-win64','chrome.exe'),headless:false,args:['--no-first-run']};
 const browser=data.browserProfile?null:await chromium.launch(options);
 const context=browser?await browser.newContext():await chromium.launchPersistentContext(data.browserProfile,options);
 const page=context.pages()[0]||await context.newPage();
 let connected=true;
 context.once('close',()=>{connected=false;});
 const closeWatcher=data.closeFile?setInterval(()=>{
  if(fs.existsSync(data.closeFile)){
   clearInterval(closeWatcher);
   void context.close().catch(()=>{});
  }
 },100):null;
 closeWatcher?.unref();
 await page.goto(data.url,{waitUntil:'domcontentloaded',timeout:60000});
 const attempted=new Set();let stopped=false;
 while(!stopped&&connected&&!freehand?.finished){
  await new Promise(r=>setTimeout(r,700));if(page.isClosed())break;
  let current;try{current=new URL(page.url());}catch{continue;}
  if(!['auth.openai.com','auth0.openai.com'].includes(current.hostname)||current.protocol!=='https:')continue;
  try {
   if(data.email&&data.password&&await fillStep(page,data,attempted)==='manual'){stopped=true;break;}
  } catch(error) {
   if(page.isClosed()||!connected)break;
   if(error.name==='TimeoutError'||/Execution context was destroyed|Cannot find context/.test(error.message))continue;
   throw error;
  }
 }
 data.password='';data.secret='';
 // Keep the browser available for manual steps until the native login finishes/cancels.
 while(connected&&!page.isClosed()&&!freehand?.finished)await new Promise(r=>setTimeout(r,500));
 if(closeWatcher)clearInterval(closeWatcher);
 if(freehand){try { if(freehand.finished)await freehand.completion;else throw Error('Вход Freehand прерван'); } finally {freehand.close();if(browser)await browser.close();else await context.close();}}
}
if(require.main===module)run().catch(()=>{process.stderr.write('Автовход не завершён. Повторите вход вручную.\n');process.exitCode=1;});
module.exports={totp,run,detectStep,fillStep};
