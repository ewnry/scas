const assert=require('node:assert/strict');const path=require('node:path');const fs=require('node:fs');
const {chromium}=require('../login-runtime/node_modules/playwright');const {totp,detectStep,fillStep}=require('../login-helper.cjs');
const browserPath=process.env.SCAS_TEST_BROWSER || path.resolve('build/embedded-browser/'+fs.readdirSync('build/embedded-browser').find(x=>/^chromium-\d+$/.test(x))+'/chrome-win64/chrome.exe');
const secret='GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ';
const form=(title)=>`<h1>${title}</h1><fieldset><form method="post" action="/mfa-challenge/test" id="auth"><input id="code" form="auth" data-login-web-auth-control="true" type="text" name="code" autocomplete="one-time-code" maxlength="6" inputmode="numeric"><button type="submit" disabled aria-disabled="true" name="intent" value="verify">Go</button><button type="button">Alternative method</button></form></fieldset><form hidden method="post" action="/mfa-challenge/test"></form><script>window.submissions=[];var form=document.querySelector('#auth');form.oninput=()=>{const button=form.querySelector('button');button.disabled=document.querySelector('#code').value.length!==6;button.setAttribute('aria-disabled',String(button.disabled));};form.onsubmit=e=>{e.preventDefault();submissions.push(new FormData(form).get('code'));};</script>`;
(async()=>{
 for(const [seconds,expected] of [[59,'287082'],[1111111109,'081804'],[1111111111,'050471'],[1234567890,'005924'],[2000000000,'279037'],[20000000000,'353130']])assert.equal(totp(secret,seconds*1000),expected);
 const browser=await chromium.launch({executablePath:browserPath,headless:true});try{
 const page=await browser.newPage();await page.route('https://auth.openai.com/**',r=>r.fulfill({contentType:'text/html',body:'<body></body>'}));await page.goto('https://auth.openai.com/mfa-challenge/test');
 for(const title of ['Проверьте приложение для аутентификации','Check your authenticator app','認証アプリを確認してください','Vérifiez votre application','']){
  await page.setContent(form(title));assert.equal((await detectStep(page)).kind,'totp');const attempts=new Set();assert.equal(await fillStep(page,{secret},attempts),'totp');const codes=await page.evaluate(()=>submissions);assert.equal(codes.length,1);assert([totp(secret),totp(secret,Date.now()-30000)].includes(codes[0]));await fillStep(page,{secret},attempts);assert.equal((await page.evaluate(()=>submissions)).length,1);
 }
 await page.setContent(form(''));assert.equal(await fillStep(page,{secret:''},new Set()),'wait');assert.equal(await page.locator('#code').inputValue(),'');
 await page.setContent('<form action="/mfa-challenge/test"><input autocomplete="one-time-code" type="text" inputmode="numeric" name="sms_code"><input type="tel" name="phone" autocomplete="tel"><button type="submit">Go</button></form>');assert.equal((await detectStep(page)).kind,'manual');
 await page.setContent('<form action="/email-verification"><input type="text" name="code" autocomplete="one-time-code" maxlength="6" inputmode="numeric"><button type="submit">Go</button></form>');assert.equal((await detectStep(page)).kind,'manual');
 await page.setContent('<form action="/mfa-challenge/test">'+Array.from({length:6},(_,i)=>`<input name="digit${i}" maxlength="1" inputmode="numeric">`).join('')+'<button type="submit">Go</button></form><script>window.submitted="";document.querySelector("form").onsubmit=e=>{e.preventDefault();submitted=[...document.querySelectorAll("input")].map(x=>x.value).join("");};</script>');assert.equal((await detectStep(page)).indexes.length,6);await fillStep(page,{secret},new Set());assert.equal((await page.evaluate(()=>submitted)).length,6);
 await page.setContent(form('')+'<div id="challenge-form">Manual check</div>');
 const pendingCaptcha=new Set();
 assert.equal(await fillStep(page,{secret},pendingCaptcha),'wait');
 assert.equal(await page.locator('#code').inputValue(),'');
 await page.locator('#challenge-form').evaluate(node=>node.remove());
 assert.equal(await fillStep(page,{secret},pendingCaptcha),'totp');
 console.log('PASS: CAPTCHA pause and resume; RFC6238; posted MFA form attributes in 5 languages including no text; disabled submit becomes enabled; no duplicate submit; missing secret waits; phone/email verification manual; six input boxes');
 }finally{await browser.close();}
})().catch(error=>{console.error(error);process.exit(1)});
