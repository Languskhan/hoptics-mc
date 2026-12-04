// HxRich (hoptics/web/scene.js): chat links and pictures. Run: node harness/web/scene_test.js
// minimal DOM stand-in, enough for HxRich
class N{constructor(t){this.tag=t;this.kids=[];this.attrs={};this.ev={}}append(...k){this.kids.push(...k)}addEventListener(e,f){this.ev[e]=f}remove(){this.removed=1}}
global.document={createDocumentFragment:()=>new N('#frag'),createElement:(t)=>new N(t),createTextNode:(t)=>({text:t}),addEventListener(){} ,hidden:false};
global.matchMedia=()=>({matches:false,addEventListener(){}});global.addEventListener=()=>{};
const src=require('fs').readFileSync(__dirname+'/../../hoptics/web/scene.js','utf8');
const {HxRich}=new Function(src+';return {HxRich};')();
let bad=0;const eq=(a,b,m)=>{if(JSON.stringify(a)!==JSON.stringify(b)){bad++;console.log('FAIL',m,JSON.stringify(a),'!=',JSON.stringify(b))}};
const flat=(f)=>f.kids.map(k=>k.text!==undefined?['t',k.text]:k.tag==='a'?['a',k.href,k.textContent]:['div',k.kids.map(a=>a.kids[0].src)]);
eq(flat(HxRich.render('see https://example.com/x. ok')),[['t','see '],['a','https://example.com/x','https://example.com/x'],['t','. ok']],'trailing dot');
eq(flat(HxRich.render('(https://en.wikipedia.org/wiki/Foo_(bar))')),[['t','('],['a','https://en.wikipedia.org/wiki/Foo_(bar)','https://en.wikipedia.org/wiki/Foo_(bar)'],['t',')']],'parens');
eq(flat(HxRich.render('javascript:alert(1) data:text/html,x')),[['t','javascript:alert(1) data:text/html,x']],'no js');
eq(flat(HxRich.render('https://google.com@evil.com/')),[['t','https://google.com@evil.com/']],'userinfo');
eq(flat(HxRich.render('lol https://media.tenor.com/abc/x.gif')),[['t','lol '],['a','https://media.tenor.com/abc/x.gif','https://media.tenor.com/abc/x.gif'],['div',['https://media.tenor.com/abc/x.gif']]],'gif');
eq(flat(HxRich.render('http://x.com/a.gif')),[['a','http://x.com/a.gif','http://x.com/a.gif']],'http pic not shown');
eq(HxRich.picture('https://giphy.com/gifs/cat-funny-dance-3o7TKSjRrfIPjeiVyM'),'https://media.giphy.com/media/3o7TKSjRrfIPjeiVyM/giphy.gif','giphy page');
eq(HxRich.picture('https://giphy.com/gifs/3o7TKSjRrfIPjeiVyM'),'https://media.giphy.com/media/3o7TKSjRrfIPjeiVyM/giphy.gif','giphy bare');
eq(HxRich.picture('https://evilgiphy.com/gifs/a-3o7TKSjRrf'),'','not giphy');
eq(HxRich.picture('https://x.com/a.gif?x=1'),'https://x.com/a.gif?x=1','query ok');
eq(flat(HxRich.render('a "https://x.org/<b>" b')),[['t','a "'],['a','https://x.org/','https://x.org/'],['t','<b>" b']],'stops at <');
const many=HxRich.render('https://a.io/1.gif https://a.io/2.gif https://a.io/3.gif https://a.io/4.gif https://a.io/1.gif');
eq(flat(many).slice(-1)[0][1].length,3,'max 3 pics');
const a=flat(HxRich.render('x https://a.io'))[1];eq(a,['a','https://a.io/','https://a.io'],'href normalised, text as typed');
const fr=HxRich.render('https://a.io');eq([fr.kids[0].target,fr.kids[0].rel],['_blank','noopener noreferrer nofollow'],'rel');
eq(flat(HxRich.render('')),[],'empty');eq(flat(HxRich.render(null)),[],'null');
eq(flat(HxRich.render('HTTPS://A.IO/Pic.GIF')).length,2,'caps');
console.log(bad?bad+' failed':'all rich-text checks pass');process.exit(bad?1:0);
