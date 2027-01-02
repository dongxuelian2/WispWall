// Offline fixture checks. Run with node tests/providers.cjs, no packages or network required.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const source=['providers_images','providers_video','providers']
  .map(file=>fs.readFileSync(path.join(__dirname,'../src/'+file+'.js'),'utf8')).join('\n');
let response, request;
const [motion, hut, wall, , , wallpapers, aniBG] = vm.runInNewContext(source + '\nproviders', {
  URLSearchParams, getText(url) { request = url; return response; }
});

async function motionBGs() {
  const card = '<a title=x href=/midnight><img src=/i/c/364x205/media/23/moon.jpg>' +
    '<span class=ttl>Moon &amp; &#x53;tar&#115;</span> <span class=frm> 4K </span></a>';
  response = '<link href=https://motionbgs.com/tag:night/ rel=canonical>' +
    '<link href=https://motionbgs.com/tag:night/2/ rel=next>' + card + card +
    card.replace('/midnight', '//untrusted.invalid') +
    card.replace('/midnight', '/wrong').replace('/i/c', 'https://untrusted.invalid/i/c');
  const list = await motion.list('all', '夜景', 1);
  assert.equal(request, 'https://motionbgs.com/search?q=night');
  assert.equal(list.length, 1);
  assert.equal(list[0].title, 'Moon & Stars');
  assert.equal(list[0].image, 'https://motionbgs.com/i/c/364x205/media/23/moon.jpg');
  assert(list.hasNext);
  await motion.list('all', '夜景', 2);
  assert.equal(request, 'https://motionbgs.com/tag:night/2/');
  response=card;
  for (const term of ['fgo', ' FGO ', 'Fate Grand Order', '命运冠位指定']) {
    await motion.list('all', term);
    assert.equal(request,'https://motionbgs.com/search?q=fate%2Fgrand%20order');
  }
  await motion.list('all', 'fgo', 2);
  assert.equal(request, 'https://motionbgs.com/search?q=fate%2Fgrand%20order&page=2');
  response = '<source src=/media/23/moon.960x540.mp4 type=video/mp4>' +
    '<a href=/dl/hd/23>1920x1080 mp4 file</a>' +
    '<a href="/dl/4k/23" rel=nofollow>Wallpaper (8Mb)<div>3840x2160 mp4 file</div></a>';
  const detail = await motion.detail(list[0]);
  assert.equal(request, 'https://motionbgs.com/midnight');
  assert.equal(detail.preview, 'https://motionbgs.com/media/23/moon.960x540.mp4');
  assert.equal(detail.file, 'https://motionbgs.com/dl/4k/23/');
  assert.equal(detail.meta, '3840×2160 · 8 MB');
  response = '<source src=/media/23/moon.960x540.mp4>';
  await assert.rejects(motion.detail(list[0]), /MP4/);
}

async function desktopHut() {
  const fetches=[];
  const backup=vm.runInNewContext(source+'\nproviders[1]',{getText:async url=>{
    fetches.push(url);
    if (fetches.length===1) throw Error('HTTP (503)');
    return '';
  }});
  await backup.list();
  assert.equal(fetches[1],'https://www.desktophut.com/');
  const denied=vm.runInNewContext(source+'\nproviders[1]',{getText:async()=>{throw Error('HTTP (429)');}});
  await assert.rejects(denied.list(),/429/);
  const card = '<a href="/brook" class="wallpaper-card"><img src="https://www.desktophut.com/images/brook.webp">' +
    '<video data-src="https://media.desktophut.com/previews/brook-preview.mp4"></video>' +
    '<span class="badge-res">2560x1440</span><h3 class="card-title">Brook Live Wallpaper</h3></a>';
  response = card + card.replace('/brook"', '/app"').replace('2560x1440','WEB') +
    card.replace('/brook"', '/bad"').replace('www.desktophut.com','www.desktophut.com.evil.invalid');
  const list = await hut.list('nature', '', 2);
  assert.equal(request, 'https://www.desktophut.com/category/nature-live-wallpapers?page=2');
  assert.equal(list.length, 1);
  assert.equal(list[0].title, 'Brook');
  assert(!list.hasNext);
  response = '<a href="https://media.desktophut.com/files/brook.mp4" download>MP4 Video · 2560x1440 · 3.9 MB</a>';
  const detail = await hut.detail(list[0]);
  assert.equal(request, 'https://www.desktophut.com/brook');
  assert.equal(detail.file, 'https://media.desktophut.com/files/brook.mp4');
  assert.equal(detail.preview, list[0].preview);
  assert.equal(detail.meta, '2560×1440 · 3.9 MB');
  response = response.replace('/brook.mp4','/brook.exe');
  await assert.rejects(hut.detail(list[0]), /MP4/);
  await hut.list('all', '伊蕾娜');
  assert.equal(request, 'https://www.desktophut.com/search/elaina');
  await hut.list('all', 'fgo');
  assert.equal(request, 'https://www.desktophut.com/search/fgo');
}

async function wallhaven() {
  const entry = {
    id:'q8d4oe', category:'anime', url:'https://wallhaven.cc/w/q8d4oe', purity:'sfw',
    path:'https://w.wallhaven.cc/full/q8/wallhaven-q8d4oe.png', thumbs:{large:'https://th.wallhaven.cc/lg/q8/q8d4oe.jpg'},
    resolution:'3840x2160', file_size:2097152
  };
  response = JSON.stringify({data:[entry, {...entry, purity:'sketchy'}, {...entry, path:'https://untrusted.invalid/a.png'}],
    meta:{current_page:1, last_page:2}});
  const list = await wall.list('anime', 'blue & green');
  const url = new URL(request);
  assert.equal(url.searchParams.get('purity'), '100');
  assert.equal(url.searchParams.get('categories'), '010');
  assert.equal(url.searchParams.get('q'), 'blue & green');
  assert.equal(list.length, 1);
  assert(list.hasNext);
  const detail = await wall.detail(list[0]);
  assert.equal(detail.file, entry.path);
  assert.equal(detail.meta, '3840×2160 · 2.0 MB');
  assert.equal((await wall.list('all', 'another query'))[0].title, detail.title);
}

async function imageFeeds() {
  const item={type:'wallpaper',title:'Blue &amp; Gold',credit_url:'https://wallpapers.com/',
    thumb:'https://wallpapers.com/images/thumbnail/forest-23.jpg',
    high:'https://wallpapers.com/images/high/forest-23.jpg',
    url:'https://wallpapers.com/wallpapers/forest-23.html'};
  response=JSON.stringify({items:[item,{...item,high:'https://other.invalid/forest.jpg'},
    {...item,credit_url:'https://other.invalid/'},{...item,thumb:item.thumb+'.exe'}]});
  const list=await wallpapers.list('all','命运冠位指定');
  assert.equal(request,'https://wallpapers.com/api/v1/keyword/fate-grand-order?limit=36');
  assert.equal(list.length,1);
  assert.equal(list[0].credit,item.credit_url);
  assert.equal(list[0].title,'Blue & Gold');
  assert.equal(list[0].file,item.high);
  assert(!(await wallpapers.list('all','xxx',2)).length);
  const missing=vm.runInNewContext(source+'\nproviders.find(p=>p.name==="Wallpapers.com")',{
    getText:async()=>{throw Error('HTTP (404)');}
  });
  assert(!(await missing.list('all','no-match')).length);

  const scene={title:'雨夜',page:'https://anibg.com/zh/backgrounds/forest/rain/',
    image:{time:'night',url:'https://anibg.com/i/s/bg-012/night-1920.jpg',
      thumbnail:'https://anibg.com/i/s/bg-012/night-640.webp'}};
  response=JSON.stringify({total:44,results:[scene,{...scene,page:'https://other.invalid/'},
    {...scene,image:{...scene.image,url:'https://anibg.com.invalid/files/x.jpg'}}]});
  const night=await aniBG.list('night','',2);
  const params=new URL(request).searchParams;
  assert.equal(params.get('time'),'night');
  assert.equal(params.get('offset'),'16');
  assert.equal(night.length,1);
  assert.equal(night[0].file,scene.image.url);
  assert(night.hasNext);
  assert(!(await aniBG.list('night','',3)).hasNext);
}

async function catalog() {
  // Test the combined feed and card reconciliation with the real message
  // protocol, a minimal DOM and canned provider replies, never a network.
  const js=fs.readFileSync(path.join(__dirname,'../src/online.js'),'utf8');
  const sent=[], elements={};
  let reply;
  const node=()=>({
    dataset:{}, style:{}, children:[], classList:{toggle(){}}, namespaceURI:'svg',
    setAttribute(){}, append(...children){this.children.push(...children);},
    prepend(...children){this.children.unshift(...children);},
    replaceChildren(...children){this.children=children;},
    matches(){return false;},querySelectorAll(){return [];},paused:true,pause(){},
    get firstElementChild(){return this.children[0];},
    get nextElementSibling(){return this.parent.children[this.parent.children.indexOf(this)+1];},
    remove(){if(this.parent) this.parent.children.splice(this.parent.children.indexOf(this),1);},
    insertBefore(child,ref){
      child.remove();
      child.parent=this;
      this.children.splice(ref?this.children.indexOf(ref):this.children.length,0,child);
    },
    getBoundingClientRect(){return {width:48,height:165};}, offsetWidth:65, contains(){return false;}
  });
  const env=vm.createContext({
    document:{getElementById:id=>elements[id]??=node(),addEventListener(){},createElement:node,createElementNS:node},
    ResizeObserver:class {observe(){}}, Option:class {constructor(label,value){this.label=label;this.value=value;}},
    getComputedStyle:()=>({columnGap:'6px',paddingLeft:'8px',rowGap:'15px',gridTemplateColumns:'240px 240px 240px 240px'}),
    window:{chrome:{webview:{postMessage:x=>sent.push(x),addEventListener:(_,fn)=>{reply=fn;}}}},
    IntersectionObserver:class {disconnect(){} observe(){} unobserve(){} takeRecords(){}},
    setTimeout,clearTimeout,URLSearchParams
  });
  const run=code=>vm.runInContext(code,env);
  run(source+'\nconst otherSources=providers.splice(3);\n'+js);
  const beforeResize=sent.length;
  run('strip.clientWidth=420; tabs()');
  assert(run('visibleTopics>0 && visibleTopics<chips.length && !extra.hidden'));
  run('strip.clientWidth=1500; fitTopics()');
  assert(run('visibleTopics===chips.length && extra.hidden'));
  assert.equal(sent.length,beforeResize);
  const settle=()=>new Promise(resolve=>setImmediate(resolve));
  reply({data:'restore\t'});
  assert.equal(sent.filter(line=>line.startsWith('get\t')).length,3);
  run("channel='image';load(1)");
  assert.equal(sent.filter(line=>line.startsWith('abort\t')).length,3);
  reply({data:'2\tok\tstale'});
  reply({data:'4\tok\t'+response});
  await settle();
  assert.equal(run('results.length'),1);
  assert.equal(run('results[0].source'),'Wallhaven');
  run("channel='all';load(1)");
  reply({data:'5\terror\tUnavailable'});
  reply({data:'6\terror\tUnavailable'});
  reply({data:'7\tok\t'+response});
  await settle();
  assert.equal(run('failures.length'),2);
  assert.equal(run('results.length'),2);
  assert.equal(run('results[1].source'),'Wallpaper Engine Space');
  assert.equal(run('pending.size'),0);
  assert.equal(run("interleave([[{url:'A'},{url:'C'}],[{url:'B'},{url:'A'}]]).map(x=>x.url).join('')"),'ABC');
  assert.equal(run("query='伊蕾娜';spaceItems()[0].meta"),'1080p · 预览版');
  assert.equal(run("channel='image';spaceItems().length"),0);

  // A dropped connection to one provider must not blank working search
  // results or turn a successful empty response into a global outage.
  const match='<a href="/ishtar"><img src="/i/c/364x205/media/181/ishtar.jpg">'+
    '<span class="ttl">Ishtar (Fate/Grand Order)</span></a>';
  const failed='error\t网络连接失败 (12029)';
  function search(q) {
    elements.query.value=q;
    run("channel='video'; $('search').onsubmit({preventDefault(){}})");
    const requests=sent.slice(-2).map(s=>s.split('\t'));
    assert(requests.every(([kind])=>kind==='get'));
    return requests.map(([,id,url])=>({url,finish:data=>reply({data:id+'\t'+data})}));
  }
  let [first,second]=search('fgo');
  assert.equal(first.url,'https://motionbgs.com/search?q=fate%2Fgrand%20order');
  assert.equal(second.url,'https://www.desktophut.com/search/fgo');
  second.finish(failed);
  await settle();
  assert.equal(run('waiting'),1);
  assert.equal(elements.retry.hidden,true);
  first.finish('ok\t'+match);
  await settle();
  assert.equal(run('results[0].title'),'Ishtar (Fate/Grand Order)');
  assert.equal(run('waiting'),0);

  [first,second]=search('fgo');
  first.finish('ok\t'+match);
  second.finish('ok\t<link rel="next">');
  await settle();
  const beforeNext=sent.length;
  run("load(2)");
  assert.equal(sent.length,beforeNext+1);
  const [,nextId,nextUrl]=sent.at(-1).split('\t');
  assert.equal(nextUrl,'https://www.desktophut.com/search/fgo?page=2');
  reply({data:nextId+'\tok\t'});
  await settle();
  assert.equal(run('waiting+pending.size'),0);

  [first,second]=search('unmatched');
  first.finish('ok\t<h1>No Results Found</h1>');
  second.finish(failed);
  await settle();
  assert.match(elements.hint.textContent,/未找到.*部分站点/);
  assert.match(elements.hint.title,/DesktopHut.*12029/);
  assert.equal(elements.retry.hidden,false);
  [first,second]=search('offline');
  first.finish(failed);
  second.finish(failed);
  await settle();
  assert.match(elements.hint.textContent,/暂时无法加载/);
  assert.equal(elements.retry.hidden,false);
  const stale=search('fgo');
  [first,second]=search('new query');
  stale[0].finish('ok\t'+match);
  stale[1].finish(failed);
  first.finish('ok\t');
  second.finish('ok\t');
  await settle();
  assert.equal(elements.hint.textContent,'没有找到匹配的壁纸');
  assert.equal(elements.hint.title,'');
  assert.equal(run('results.length+pending.size+failures.length'),0);

  // Changing media type on page one shares the same source requests, even
  // while they are in flight. Only three GETs, down from 9 GETs and 6 aborts.
  const filter=type=>elements.channels.children.find(btn=>btn.dataset.type===type).onclick();
  const beforeFilters=sent.length;
  run("channel='all'; query=$('query').value='test'; load(1)");
  const requests=sent.slice(beforeFilters).map(line=>line.split('\t'));
  assert.equal(requests.length,3);
  assert(requests.every(([kind])=>kind==='get'));
  filter('video');
  filter('image');
  filter('all');
  elements.search.onsubmit({preventDefault(){}});
  assert.equal(sent.length,beforeFilters+3);
  const hutMatch='<a href="/brook"><img src="https://www.desktophut.com/images/brook.webp">'+
    '<span class="badge-res">2560x1440</span><h3 class="card-title">Brook Live Wallpaper</h3></a>';
  for(const [i,text] of [match,hutMatch,response].entries()) reply({data:requests[i][1]+'\tok\t'+text});
  await settle();
  assert.equal(run('results.length'),3);
  const firstCard=elements.grid.children[0];
  filter('video');
  await settle();
  assert.equal(run("results.map(x=>x.source).join(',')"),'MotionBGs,DesktopHut');
  assert.equal(elements.grid.children[0],firstCard);
  assert.equal(run('more.length'),0);
  filter('image');
  await settle();
  assert.equal(run('results[0].source'),'Wallhaven');
  assert.equal(run('more.length'),1);
  filter('all');
  await settle();
  assert.equal(elements.grid.children.length,3);
  assert.equal(sent.length,beforeFilters+3);

  // Restoring a hidden tab reuses its visible lists. A manual reload and
  // a category change still replace the cache and cancel obsolete requests.
  reply({data:'hide'});
  const snapshot=sent.at(-1);
  assert(snapshot.startsWith('restore\t'));
  reply({data:'show'});
  reply({data:snapshot});
  const afterRestore=sent.length;
  filter('video');
  await settle();
  assert.equal(sent.length,afterRestore);
  assert.equal(elements.grid.children.length,2);
  elements.reload.onclick();
  assert.equal(sent.length,afterRestore+2);
  run("selectTopic('nature')");
  assert.equal(sent.slice(afterRestore).filter(line=>line.startsWith('abort\t')).length,2);
  assert.equal(sent.length,afterRestore+6);
  const [motionId,hutId]=sent.slice(-2).map(line=>line.split('\t')[1]);
  reply({data:motionId+'\tok\t'+match});
  reply({data:hutId+'\t'+failed});
  await settle();
  filter('all');
  const missing=sent.slice(afterRestore+6).map(line=>line.split('\t'));
  assert.equal(missing.length,2);
  assert(missing[0][2].includes('desktophut.com/category/nature'));
  assert(missing[1][2].includes('wallhaven.cc'));
  filter('video');
  reply({data:missing[0][1]+'\tok\t'+hutMatch});
  await settle();
  assert.equal(elements.grid.children.length,2);
  assert.equal(run('waiting+failures.length'),0);
  reply({data:'hide'});
  assert(!sent.at(-1).startsWith('restore\t'));
  reply({data:missing[1][1]+'\tok\t'+response});
  await settle();
  assert(sent.at(-1).startsWith('restore\t'));
  assert.equal(JSON.parse(sent.at(-1).slice(8)).results.length,2);
  reply({data:'show'});

  // Use all sources at once. Only three lists can occupy native slots at
  // once and a detail request still starts immediately.
  run("providers.push(...otherSources); channel='all';category='all';query='';load(1)");
  assert.equal(run("Array.from(pending.values()).filter(t=>t.started).length"),3);
  assert(run('pending.size>=9'));
  run("getText('https://motionbgs.com/test','detail').catch(()=>{})");
  assert.match(sent.at(-1),/motionbgs\.com\/test/);
  const sentStart=sent.length;
  run("abort('detail'); channel='video'; query='x';load(1)");
  assert.equal(sent.slice(sentStart).filter(x=>x.startsWith('abort')).length,4);
  const firstID=sent.at(-3).split('\t')[1];
  reply({data:firstID+'\tok\t'});
  await settle();
  assert.match(sent.at(-1),/livewallpapers4free\.com/);

  // A viewport of three rows plus the overscan can never materialize a
  // full catalog. Exercise loading, eviction, backfill, retry and exhaustion.
  run(`
    let offline=false, perBatch=97;
    providers.splice(0,providers.length,{
      name:'Fixture',kind:'image',categories:{all:''},
      async list(c,q,n) {
        if(offline) throw Error('offline');
        const items=Array.from({length:perBatch},(_,i)=>({title:'Card',image:'x',url:'i'+n+'-'+i}));
        if(n===7) items.forEach((item,i)=>item.url='i6-'+i);
        return Object.assign(items,{hasNext:true});
      }
    });
    grid.clientWidth=1000;
    scrollBox.clientHeight=540;
    Object.defineProperty(scrollBox,'scrollHeight',{get:()=>Math.ceil((results.length+skipped%columns)/columns)*180});
    const down=()=>{scrollBox.scrollTop=scrollBox.scrollHeight-540;scrollBox.onscroll()};
    channel='all';query='feed';load(1)
  `);
  await settle();
  assert.equal(run('page'),1);
  assert.equal(run('grid.children.length'),20);
  run("inactive=true;down()");
  await settle();
  assert.equal(run('page'),1);
  reply({data:'show'});
  await settle();
  assert.equal(run('page'),2);
  run("offline=true;down();down()");
  await settle();
  assert.equal(run('page'),2);
  assert.equal(run('results.length'),194);
  assert.equal(elements.again.hidden,false);
  run('offline=false');
  elements.again.onclick();
  await settle();
  for (const page of [4,5,6]) {
    run('down();down()');
    await settle();
    assert.equal(run('page'),page);
    assert(run('grid.children.length<=32 && results.length<=520'));
    assert(run('new Set(results.map(i=>i.url)).size===results.length'));
  }
  assert.equal(run('skipped'),97);
  run('down()');
  await settle();
  assert.equal(run('more.length'),0);
  assert.equal(run('page'),6);
  assert.equal(run('results.length'),485);
  run('scrollBox.scrollTop=0;scrollBox.onscroll()');
  await settle();
  assert.equal(run('skipped'),0);
  assert.equal(run('results[0].url'),'i1-0');
  assert.equal(run('scrollBox.scrollTop'),24*180);
  assert.equal(run('results.filter(i=>i.url==="i2-0").length'),1);
  assert(run('grid.children.length<=32 && results.length<=520'));
  reply({data:'hide'});
  const back=sent.at(-1);
  reply({data:'show'});
  reply({data:back});
  assert.equal(run('scrollBox.scrollTop'),24*180);
  assert.equal(run('more.length'),1);
  assert.equal(run('waiting+pending.size'),0);
}

(async () => {
  await motionBGs();
  await desktopHut();
  await imageFeeds();
  await wallhaven();
  await catalog();
  console.log('Provider and mixed catalog fixtures passed.');
})().catch(error => { console.error(error); process.exitCode = 1; });
