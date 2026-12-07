const fs=require('fs'),assert=require('assert');
const source=fs.readFileSync('src/loading/LoadingMenu.as','utf8').replace(/\r\n/g,'\n');
const start=source.indexOf('var lifetimeCatalog:Array',source.indexOf('private function LSCDrawExtras'));
const end=source.indexOf('if(lifetimeGroups.length > 0)',start);
const body=source.slice(start,end).replace(/var (\w+):\w+/g,'let $1').replace(/\bint\(/g,'Math.trunc(');
Array.NUMERIC=16;Array.prototype.sortOn=function(key){return this.sort((a,b)=>a[key]-b[key]);};
const run=new Function('snapshot','with(this){'+body+'return {catalog:lifetimeCatalog,pages:lifetimeGroups};}');
const snapshot=Object.fromEntries(Array.from({length:67},(_,i)=>['stat_counter_'+i,String(i)]));
const ctx={LSCLifetimeSeed:123,LSCOptions:{page_count:5,hide_zero:0,lifetime_mode:0,lifetime_general:0,lifetime_combat:112},LSCIsZeroStat:v=>Number(v)===0};
let result=run.call(ctx,snapshot);assert.equal(result.catalog.length,67);assert.equal(result.pages.length,5);assert(result.pages.every(p=>p.items.length===4));
const first=result.pages.flatMap(p=>p.items.map(i=>i.label));assert.equal(new Set(first).size,20);
ctx.LSCOptions.hide_zero=1;const onlyTwo=Object.fromEntries(Object.entries(snapshot).map(([k])=>[k,'0']));onlyTwo.stat_counter_12='3';onlyTwo.stat_counter_66='4';
result=run.call(ctx,onlyTwo);assert.equal(result.pages.length,1);assert.equal(result.pages[0].items.length,2);assert(result.pages[0].items.every(i=>i.value!=='0'));
onlyTwo.stat_counter_12=onlyTwo.stat_counter_66='0';assert.equal(run.call(ctx,onlyTwo).pages.length,0);
ctx.LSCLifetimeSeed=987;ctx.LSCOptions.hide_zero=0;assert.notDeepEqual(run.call(ctx,snapshot).pages.flatMap(p=>p.items.map(i=>i.label)),first);
for(const file of ['src/settings-catalog.json','src/osf/loading-screen-configurator.json']){
 const text=fs.readFileSync(file,'utf8');assert(!/"lifetime_(mode|general|combat|exploration|crafting|quests|ship|crime)"/.test(text));assert(text.includes('hide_zero'));
}
console.log('Passed: all 67 counters remain eligible despite legacy restrictions; random pages stay unique, honor page limits, filter zeros and omit empty pages. Removed selectors absent.');

function method(name, args, until, tail=''){
 const start=source.indexOf('{', source.indexOf('private function '+name+'('));
 const end=until ? source.indexOf(until,start) : source.lastIndexOf('}',source.indexOf('private function LSCClockMode',start));
 assert(end>start);
 const body=source.slice(start+1,end)
    .replace(/var (\w+):\w+/g,'let $1').replace(/\bint\(/g,'Math.trunc(')
    .replace(/for each\(let (\w+) in /g,'for(let $1 of ');
 return new Function(...args,body+tail);
}
const testDraw=method('LSCDrawExtras',['snapshot','getTimer'],'var selected:Array','return {groups,page,showSaveStats};');
const readOptions=method('LSCReadOptions',['snapshot']);
const base={...ctx,LSCLastName:'Test',LSCLifetimeSession:0,LSCLifetimePages:[],LSCLifetimeCharacter:'',
 LSCTestManual:false,LSCTestPage:0,LSCTestNativeOffset:0,TRArtReadSnapshot(){},LSCEnabled(){return true;}};
function read(snapshot){
 readOptions.call(base,snapshot);
 return testDraw.call(base,snapshot,()=>4000);
}
const settings={lifetime_enabled:1, page_count:4, hide_zero:0};
const loading={...snapshot,settings,loadingSession:9,ready:true,character:'Test',pageOffset:0};
let current=read(loading);
assert.equal(current.groups.length,4);
assert.equal(current.page,1);
const previousPages=current.groups;
const prompt={loadingSession:9,awaitingConfirmation:true,ready:false,settings,saveLocation:'New Atlantis'};
assert.equal(read({...prompt,pageOffset:0}).groups,previousPages);
current=read({...prompt,pageOffset:1});
assert.equal(current.groups,previousPages);
assert.equal(current.page,2);
assert.equal(current.showSaveStats,false);
assert.equal(read({...prompt,pageOffset:0}).page,1);
assert.equal(read({...prompt,settings:{...settings,lifetime_enabled:0}}).showSaveStats,true);
base.LSCLastName='Other';
assert.notEqual(read(prompt).groups,previousPages);
base.LSCLastName='Test';
assert.equal(read({...prompt,loadingSession:10,saveLocation:null}).groups.length,0);
console.log('Passed: a held load retains its lifetime pages and supports both paging directions. Disabled stats, other characters, and new loads do not reuse those pages.');
