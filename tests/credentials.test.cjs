const fs=require('fs'),vm=require('vm'),assert=require('assert');const text=fs.readFileSync(require('path').join(__dirname,'../source/app.js'),'utf8');const parser=text.slice(text.indexOf('function parseCredentials'),text.indexOf('const $ = selector'));const context={};vm.createContext(context);vm.runInContext(parser,context);const parse=context.parseCredentials;
for(const delimiter of ['----','::::',';;;;','====','|',' | ',':',';',',','\t','\n',' ',' — ',' - ']){
 let v=parse(['test@example.com','p@ss!123','JBSWY3DPEHPK3PXP'].join(delimiter));assert.equal(v.email,'test@example.com');assert.equal(v.password,'p@ss!123');assert.equal(v.secret,'JBSWY3DPEHPK3PXP');
 v=parse(['p@ss!123','test@example.com'].join(delimiter));assert.equal(v.password,'p@ss!123');
}
assert.equal(parse('JBSWY3DPEHPK3PXP | test@example.com | p@ss!123').secret,'JBSWY3DPEHPK3PXP');assert.equal(parse(JSON.stringify({email:'test@example.com',password:'a:b | c,d ; x',secret:''})).password,'a:b | c,d ; x');assert.throws(()=>parse('test@example.com|JBSWY3DPEHPK3PXP|ABCDEFGHIJKLMNOP'));console.log('PASS: separators, reordered fields, JSON punctuation preservation, ambiguity rejection');
