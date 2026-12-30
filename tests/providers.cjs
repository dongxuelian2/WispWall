// Offline fixture checks. Run with node tests/providers.cjs, no packages or network required.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const source = fs.readFileSync(path.join(__dirname, '../src/providers.js'), 'utf8');
let response, request;
const [motion, hut, wall] = vm.runInNewContext(source + '\nproviders', {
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

async function catalog() {
  // Test the combined feed against the real message protocol. Replace only
  // the DOM render functions and use canned provider replies, never a network.
  const js=fs.readFileSync(path.join(__dirname,'../src/online.js'),'utf8');
  const sent=[], elements={};
  let reply;
  const node=()=>({
    dataset:{}, children:[], classList:{toggle(){}}, namespaceURI:'svg',
    setAttribute(){}, append(...children){this.children.push(...children);},
    prepend(...children){this.children.unshift(...children);},
    replaceChildren(...children){this.children=children;},
    getBoundingClientRect(){return {width:48};}, offsetWidth:65, contains(){return false;}
  });
  const env=vm.createContext({
    document:{getElementById:id=>elements[id]??=node(),addEventListener(){},createElement:node,createElementNS:node},
    ResizeObserver:class {observe(){}}, Option:class {constructor(label,value){this.label=label;this.value=value;}},
    getComputedStyle:()=>({columnGap:'6px',paddingLeft:'8px'}),
    window:{chrome:{webview:{postMessage:x=>sent.push(x),addEventListener:(_,fn)=>{reply=fn;}}}},
    IntersectionObserver:class {disconnect(){}},
    setTimeout,clearTimeout,URLSearchParams
  });
  const run=code=>vm.runInContext(code,env);
  run(source+'\n'+js);
  const beforeResize=sent.length;
  run('render=items=>{results=items}; strip.clientWidth=420; tabs()');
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
}

(async () => {
  await motionBGs();
  await desktopHut();
  await wallhaven();
  await catalog();
  console.log('Provider and mixed catalog fixtures passed.');
})().catch(error => { console.error(error); process.exitCode = 1; });
