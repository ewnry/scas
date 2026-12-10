 'use strict';
const {chromium}=require('./login-runtime/node_modules/playwright');
const crypto=require('crypto');
function totp(secret, now=Date.now()) {
 const alphabet='ABCDEFGHIJKLMNOPQRSTUVWXYZ234567';let bits='',bytes=[];
 for(const c of secret.toUpperCase().replace(/[\s=-]/g,'')){const n=alphabet.indexOf(c);if(n<0)throw Error('Invalid TOTP secret');bits+=n.toString(2).padStart(5,'0');}
 for(let i=0;i+8<=bits.length;i+=8)bytes.push(parseInt(bits.slice(i,i+8),2));
 if(bytes.length<10)throw Error('Invalid TOTP secret');
 const counter=Buffer.alloc(8);counter.writeBigUInt64BE(BigInt(Math.floor(now/30000)));
 const hash=crypto.createHmac('sha1',Buffer.from(bytes)).update(counter).digest();const offset=hash[19]&15;
 return ((hash.readUInt32BE(offset)&0x7fffffff)%1000000).toString().padStart(6,'0');
}
async function run(testPayload) {
 let input='';if (!testPayload) for await(const chunk of process.stdin){input+=chunk;if(input.length>16384)throw Error('Input too large');}
 const data=testPayload || JSON.parse(input);input='';const url=new URL(data.url);
 if(url.protocol!=='https:'||!['auth.openai.com','chatgpt.com'].includes(url.hostname))throw Error('Invalid login origin');
 if(data.secret)totp(data.secret);
 const browser=await chromium.launch({executablePath:require('path').join(__dirname,'browser','chrome-win64','chrome.exe'),headless:false,args:['--no-first-run']});
 const context=await browser.newContext();const page=await context.newPage();
 await page.goto(data.url,{waitUntil:'domcontentloaded',timeout:60000});
 const attempted=new Set();let stopped=false;const deadline=Date.now()+5*60000;
 while(!stopped&&Date.now()<deadline&&browser.isConnected()){
  await new Promise(r=>setTimeout(r,700));if(page.isClosed())break;
  let current;try{current=new URL(page.url());}catch{continue;}
  if(!['auth.openai.com','auth0.openai.com'].includes(current.hostname)||current.protocol!=='https:')continue;
  // Phone, SMS, email codes and CAPTCHA remain in the visible browser for the owner.
  const text=(await page.locator('body').innerText().catch(()=>''));
  const manual=/verify your phone|phone number|add a phone|sms|text message|check your email|email.*code|код.*почт|номер телефона|captcha|verify you are human/i.test(text);
  if(manual){stopped=true;break;}
  let inputField, value, kind;
  const password=page.locator('input[type=password]').first();
  const email=page.locator('input[type=email],input[name=username],input[name=email]').first();
  const code=page.locator('input[autocomplete=one-time-code],input[name=code],input[name=otp]').first();
  if(await password.isVisible().catch(()=>false)){inputField=password;value=data.password;kind='password';}
  else if(await email.isVisible().catch(()=>false)){inputField=email;value=data.email;kind='email';}
  else if(data.secret && /authenticator|authentication app|аутентификатор|приложени.*код/i.test(text)&&await code.isVisible().catch(()=>false)){inputField=code;value=totp(data.secret);kind='totp';}
  else continue;
  const key=page.url()+'|'+kind;if(attempted.has(key))continue;attempted.add(key);
  await inputField.fill(value);value='';
  const form=inputField.locator('xpath=ancestor::form');
  const submit=form.locator('button[type=submit],input[type=submit]').first();
  if(await submit.isVisible().catch(()=>false))await submit.click();else await inputField.press('Enter');
 }
 data.password='';data.secret='';
 // Keep the browser available for manual steps until the native login finishes/cancels.
 while(browser.isConnected())await new Promise(r=>setTimeout(r,1000));
}
if(require.main===module)run().catch(()=>{process.stderr.write('Автовход не завершён. Повторите вход вручную.\n');process.exitCode=1;});
module.exports={totp,run};
