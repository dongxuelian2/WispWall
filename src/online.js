// Only the bundled providers request text. No remote markup is inserted.
const $ = id => document.getElementById(id);
const send = data => window.chrome.webview.postMessage(data);
const pending = new Map();
// One query page, shared by the media filters. Retain parsed cards or an
// outstanding promise, never the fetched HTML or a failed request.
const pageLists = new Map();
const modal = $('preview'), clip = $('clip'), apply = $('apply'), statusLine = $('status');
let seq=0, revision=0, generation=0, channel='all', category='all', query='', page=1;
let selected=null, saving=false, full=null, applied=false, inactive=false, resumeClip=false;
let results=[], more=[], waiting=0, failures=[], publishTimer=0;
// Some search endpoints repeat page one past the end of their results.
// Track only confirmed ends, so a temporary failure never excludes a site.
let lastPages={};
const types={all:'全部',video:'动态',image:'静态'};
const topics={all:'推荐',anime:'动漫',nature:'自然',landscape:'风景',games:'游戏',space:'太空',
  car:'汽车',fantasy:'奇幻',rain:'雨天',night:'夜景',cyberpunk:'赛博朋克',pixel:'像素',abstract:'抽象',
  animals:'动物',lofi:'Lo-fi',architecture:'建筑',minimalist:'极简','4k':'4K'};
const siteName='Wallpaper Engine Space';
// WES has a separate, unprivileged first-party viewer. Mix the user's supplied
// example and videos they actually opened into the same feed. No site crawling.
const example='elaina-window-day-night-wandering-witch';
const exampleVideo='https://media.wallpaperengine.space/wallpapers/v1/'+example+'.mp4';
const viewed=new Set();
function mergeViewed() {
  if (waiting || !results.length || inactive || modal.open || page!==1) return;
  const entries=spaceItems().filter(item=>!results.some(row=>row.file===item.file));
  if(entries.length) render([...entries,...results]);
}
function spaceItems(unfiltered=false) {
  if (!unfiltered && (page!==1 || channel==='image')) return [];
  const items=[];
  for (const file of [...viewed,exampleVideo]) {
    const slug=file.split('/').pop().slice(0,-4);
    if (items.some(x=>x.slug===slug)) continue;
    const original=slug===example;
    const title=original?'伊蕾娜 · 窗边昼夜':slug.replace(/-/g,' ').replace(/\b\w/g,c=>c.toUpperCase());
    const tags=original?'anime wandering witch 魔女之旅 伊雷娜':'';
    const term=(title+' '+slug.replace(/-/g,' ')+' '+tags+' '+siteName).toLowerCase();
    if (!unfiltered && query && !term.includes(query.toLowerCase().replace(/-/g,' '))) continue;
    if (!unfiltered && !query && category!=='all' && !term.includes(category)) continue;
    items.push({slug,title,source:siteName,kind:'video',file,preview:file,
      image:original?'https://media.wallpaperengine.space/posters/v1/elaina-window-day-night-wandering-witch.webp':'',
      url:'https://www.wallpaperengine.space/zh-cn/wallpaper/'+slug,
      meta:original?'1080p · 预览版':'预览版'});
  }
  return items;
}

// The host keeps just the model after 30 s off-tab, with no running page.
function remember() {
  if (!inactive || pending.size || waiting || saving) return;
  send('restore\t' + JSON.stringify({
    channel, category, query, draft:$('query').value, page,
    results, more, lastPages, scroll:$('scroll').scrollTop, selected, resumeClip, success:applied
  }));
}
function restore(json) {
  if (!json) { load(1); return; }
  const state=JSON.parse(json);
  channel=state.channel;
  category=state.category;
  lastPages=state.lastPages || {};
  query=state.query;
  $('query').value=state.draft;
  if (!state.results.length) {load(state.page);return;}
  startPage(state.page);
  more=state.more;
  for (const p of providers) {
    const items=state.results.filter(item=>item.source===p.name);
    if (items.length) pageLists.set(p.name,Promise.resolve({items,hasNext:more.includes(p.name)}));
  }
  render(state.results);
  $('scroll').scrollTop=state.scroll;
  if (state.selected) inspect(state.selected,state);
}
function pausePreview() {
  if (!clip.paused) resumeClip = true;
  clip.pause();
}
function playPreview() {
  if (!resumeClip || inactive || document.hidden || clip.hidden || saving || applied) return;
  resumeClip = false;
  clip.play().catch(()=>{});
}

function abort(group) {
  for(const [id,task] of pending) if(task.group===group) {
    pending.delete(id);
    send(task.kind==='get'?'abort\t'+id:'cancel');
    task.reject(new Error('已取消'));
  }
}
function request(kind,url,title='',group='detail') {
  return new Promise((resolve,reject)=>{
    const id=++seq;
    pending.set(id,{kind,group,resolve,reject});
    send([kind,id,url,title.replace(/[\t\r\n]/g,' ')].join('\t'));
  });
}
function getText(url,group='list') {return request('get',url,'',group);}
window.chrome.webview.addEventListener('message', ({data})=>{
  if(data.startsWith('visited\t')) {
    for(const url of data.slice(8).split('\t'))
      if(/^https:\/\/media\.wallpaperengine\.space\/wallpapers\/(?:v\d+\/)?[\w-]{1,220}\.mp4$/.test(url)) viewed.add(url);
    mergeViewed();
    return;
  }
  if (data.startsWith('restore\t')) { restore(data.slice(8)); return; }
  if (data.startsWith('search\t')) { window.searchAlternative(data.slice(7)); return; }
  if (data==='hide') {
    inactive = true;
    pausePreview();
    syncThumbnails();
    remember();
    return;
  }
  if (data==='show') { inactive=false; syncThumbnails(); playPreview(); return; }
  const i=data.indexOf('\t'), j=data.indexOf('\t',i+1);
  const id=Number(data.slice(0,i)), task=pending.get(id);
  if (!task) return;
  const kind = data.slice(i+1,j), value = data.slice(j+1);
  if (kind === 'progress') {
    const [done, total] = value.split('\t').map(Number);
    const mb = n => (n/1048576).toFixed(1) + ' MB';
    if (total) {
      $('meter').max = total;
      $('meter').value = done;
    }
    statusLine.textContent = '已下载 ' + mb(done) + (total ? ' / ' + mb(total) : '');
    return;
  }
  pending.delete(id);
  if (kind === 'ok') task.resolve(value);
  else task.reject(new Error(value));
});

function el(tag, text) {
  const node = document.createElement(tag);
  if (text) node.textContent = text;
  return node;
}
function icon(path) {
  const svg = document.createElementNS('http://www.w3.org/2000/svg','svg');
  const p = document.createElementNS(svg.namespaceURI,'path');
  svg.setAttribute('viewBox','0 0 24 24');
  p.setAttribute('d',path);
  svg.append(p);
  return svg;
}
const playIcon='M8 5v14l11-7z';
// Measure the actual chip widths once per CSS sizing change. Resizing only
// changes the overflow menu, leaving cards, selection and requests intact.
const strip=$('categories'), topicList=Object.entries(topics), extra=el('select');
extra.setAttribute('aria-label','更多分类');
function selectTopic(key) {
  if (key===category && !query) return;
  category=key;
  query=$('query').value='';
  load(1);
}
const chips=topicList.map(([key,label])=>{
  const btn=el('button',label);
  btn.onclick=()=>selectTopic(key);
  return btn;
});
extra.onchange=()=>selectTopic(extra.value||'all');
strip.append(...chips,extra);
let widths, menuWidth, sizeKey, visibleTopics=-1;
function highlightTopics() {
  chips.forEach((btn,i)=>btn.setAttribute('aria-pressed',!query && category===topicList[i][0]));
  extra.value=query?'':category;
  if (!extra.value) extra.value='';
  extra.classList.toggle('active',!!extra.value);
}
function fitTopics() {
  const room=strip.clientWidth;
  if (!room) return;
  const gap=parseFloat(getComputedStyle(strip).columnGap);
  const key=gap+'-'+getComputedStyle(chips[0]).paddingLeft;
  const focused=document.activeElement;
  if (sizeKey!==key) {
    sizeKey=key;
    for (const chip of chips) chip.hidden=false;
    extra.hidden=false;
    widths=chips.map(btn=>btn.getBoundingClientRect().width+gap);
    menuWidth=extra.offsetWidth;
    visibleTopics=-1;
  }
  let total=widths.reduce((a,b)=>a+b,0), count=chips.length;
  if (total-gap>room) {
    while (count && total+menuWidth>room) total-=widths[--count];
  }
  if (count===visibleTopics) return;
  visibleTopics=count;
  chips.forEach((btn,i)=>{btn.hidden=i>=count;});
  extra.hidden=count===chips.length;
  extra.replaceChildren(new Option('更多',''),...topicList.slice(count).map(([key,label])=>new Option(label,key)));
  highlightTopics();
  if (strip.contains(focused) && focused.hidden) {
    const active=chips.find(btn=>btn.getAttribute('aria-pressed')==='true');
    (extra.hidden ? active || chips.at(-1) : extra).focus({preventScroll:true});
  }
}
new ResizeObserver(fitTopics).observe(strip);
$('channels').append(...Object.entries(types).map(([key,label])=>{
  const btn=el('button',label);
  btn.dataset.type=key;
  if(key!=='all') btn.prepend(icon(key==='video'? 'M3 4h18v16H3z M10 9v6l5-3z':'M3 4h18v16H3z M3 17l5-5 4 4 4-6 5 7 M8 8h1'));
  btn.onclick=()=>{
    if(key===channel) return;
    channel=key;
    load(1,page===1);
  };
  return btn;
}));
function tabs() {
  for(const btn of $('channels').children)
    btn.setAttribute('aria-pressed',btn.dataset.type===channel);
  fitTopics();
  highlightTopics();
}
const thumbnails=new IntersectionObserver(entries=>{
  for (const e of entries) if(e.isIntersecting && e.target.isConnected) {
    thumbnails.unobserve(e.target);
    e.target.src=e.target.dataset.src;
  }
},{root:$('scroll'),rootMargin:'140px'});
// Reflowing an obscured grid shouldn't initiate new image or video requests.
function syncThumbnails() {
  if (inactive || document.hidden || modal.open) {
    thumbnails.disconnect();
    thumbnails.takeRecords();
    return;
  }
  for (const item of $('grid').querySelectorAll('[data-src]:not([src])')) thumbnails.observe(item);
}
function tile(item) {
  const btn = el('button'), art = el('span'), img = el(item.image?'img':'video');
  btn.className = 'tile';
  btn.title = item.title+' · '+item.source;
  art.className = 'art';
  img.alt = '';
  if (!item.image) {img.muted=true;img.preload='metadata';img.playsInline=true;}
  img.decoding = 'async';
  img.onerror = () => { img.alt = '缩略图未加载，点击重试预览'; };
  img.dataset.src = item.image || item.preview+'#t=0.1';
  if (!inactive && !document.hidden && !modal.open) thumbnails.observe(img);
  art.append(img,el('b',item.meta));
  art.append(el('small',item.source));
  if (item.kind==='video') {
    const play = el('i');
    play.append(icon(playIcon));
    art.append(play);
  }
  btn.append(art,el('strong',item.title));
  btn.onclick = () => inspect(item);
  // Sibling buttons preserve normal Enter/Space behavior without nesting
  // controls or accidentally opening the preview on the same click.
  const entry = el('div'), quick = el('button');
  entry.className = 'entry';
  quick.className = 'quick';
  const action=item.slug?'保存预览并应用':'下载并应用';
  quick.setAttribute('aria-label',action+' '+item.title);
  quick.append(icon('M12 3v12 M7 10l5 5 5-5 M4 15v5h16v-5'),action);
  quick.onclick = () => inspect(item, null, true);
  entry.append(btn, quick);
  return entry;
}

function startPage(number,reuse=false) {
  if(!reuse) {
    pageLists.clear();
    abort('list');
  }
  clearTimeout(publishTimer);
  publishTimer=0;
  failures=[];
  more=[];
  page=number;
  tabs();
  thumbnails.disconnect();
  $('scroll').scrollTop=0;
  $('message').hidden=false;
  $('hint').textContent='正在加载…';
  $('hint').title=$('count').title='';
  $('count').textContent='';
  $('prev').disabled=page<=1;
  $('next').disabled=$('retry').hidden=true;
  $('page').textContent='第 '+page+' 页';
  const kept=reuse ? results.filter(item=>channel==='all' || channel===item.kind) : [];
  if(kept.length) {
    // Retain matching thumbnail nodes even if another source is still pending.
    render(kept);
    syncThumbnails();
  } else {
    results=[];
    $('grid').replaceChildren();
  }
}
function render(items) {
  // Reuse existing cards so finishing a slower request does not reset focus,
  // restart thumbnail loads or move the card under the cursor.
  const grid=$('grid');
  const nodes=new Map(results.map((item,i)=>[item.url,grid.children[i]]));
  results=items;
  $('message').hidden=!!items.length;
  $('count').textContent=items.length?'共 '+items.length+' 款':'';
  $('count').title=failures.join('\n');
  let cursor=grid.firstElementChild;
  for(const item of items) {
    const node=nodes.get(item.url)||tile(item);
    if(node!==cursor) grid.insertBefore(node,cursor);
    cursor=node.nextElementSibling;
  }
  while(cursor) {const next=cursor.nextElementSibling; cursor.remove();cursor=next;}
  $('next').disabled=!more.length;
}
function interleave(groups) {
  const mixed=[],seen=new Set();
  const end=Math.max(...groups.map(g=>g.length));
  for(let i=0;i<end;i++) for(const list of groups) {
    const item=list[i];
    if(!item || seen.has(item.url)) continue;
    seen.add(item.url);
    mixed.push(item);
  }
  return mixed;
}
function listFor(p,number) {
  if(pageLists.has(p.name)) return pageLists.get(p.name);
  const native=Object.hasOwn(p.categories,category);
  const keyword=query || (native?'':category==='pixel'?'pixel art':category);
  const task=p.list(native?category:'all',keyword,number).then(rows=>({
    items:rows.map(item=>({...item,source:p.name,kind:p.kind})),
    hasNext:rows.hasNext
  }));
  pageLists.set(p.name,task);
  task.catch(()=>{if(pageLists.get(p.name)===task) pageLists.delete(p.name);});
  return task;
}
function load(number,reuse=false) {
  const turn=++generation;
  startPage(number,reuse);
  if (number===1) lastPages={};
  const active=providers.filter(p=>(channel==='all' || channel===p.kind) &&
                                  number<=(lastPages[p.name] ?? Infinity));
  const groups=active.map(()=>[]);
  groups.push(spaceItems());
  waiting=active.length;
  function publish() {
    if(turn!==generation) return;
    publishTimer=0;
    groups[groups.length-1]=spaceItems();
    let items=interleave(groups);
    if(results.length && ($('scroll').scrollTop || $('grid').matches(':hover,:focus-within') || modal.open)) {
      // Keep every visible card in place, including on ultrawide displays.
      const grid=$('grid'), bottom=$('scroll').getBoundingClientRect().bottom;
      let end=12;
      while (end<results.length && grid.children[end].getBoundingClientRect().top<bottom) ++end;
      const locked=results.slice(0,end);
      const used=new Set(locked.map(item=>item.url));
      items=[...locked,...items.filter(item=>!used.has(item.url))];
    }
    if(items.length) render(items);
    else if(!waiting) {
      const hint=$('hint');
      hint.title=failures.join('\n');
      if(failures.length && failures.length===active.length)
        hint.textContent='暂时无法加载壁纸，请稍后重试。';
      else if(failures.length)
        hint.textContent='可用站点中未找到匹配的壁纸，部分站点暂时无法访问。';
      else hint.textContent='没有找到匹配的壁纸';
      $('retry').hidden=false;
    }
    remember();
  }
  if (!active.length) {publish();return;}
  active.forEach(async (p,index)=>{
    try {
      const rows=await listFor(p,number);
      if(turn!==generation) return;
      groups[index]=rows.items;
      if(rows.hasNext) {
        more.push(p.name);
        delete lastPages[p.name];
      } else lastPages[p.name]=number;
    } catch(e) {
      if(turn===generation) failures.push(p.name+' · '+e.message);
    } finally {
      if(turn===generation) {
        --waiting;
        if(!waiting) {clearTimeout(publishTimer);publish();}
        else if(!publishTimer) publishTimer=setTimeout(publish,300);
      } else if(inactive) remember(); // A hidden source may be the final outstanding request.
    }
  });
  // Show immediately usable matches even if all remote lists time out.
  if(groups.at(-1).length) publishTimer=setTimeout(publish,600);
}
function stopVideo() {
  resumeClip = false;
  clip.pause();
  clip.hidden = true;
  clip.onerror = null;
  clip.removeAttribute('src');
  clip.load();
}
function setBusy(on) {
  saving = on;
  $('close').disabled = on;
  $('meter').removeAttribute('value');
  $('meter').hidden = $('cancel').hidden = !on;
  apply.disabled = on || !selected?.file;
  apply.textContent = on ? '下载中…' : selected?.slug ? '保存预览并应用' : '下载并应用';
}
async function inspect(item, state = null, immediate = false) {
  if (modal.open || saving) return;
  const current=providers.find(p=>p.name===item.source) || {name:siteName,kind:'video'};
  const turn = ++revision;
  selected = item;
  applied = false;
  setBusy(false);
  apply.disabled = true;
  $('title').textContent = $('title').title = item.title;
  $('info').textContent = current.name + '  ·  ' + item.meta;
  if(item.image) $('still').src = item.image;
  $('still').hidden = !item.image;
  statusLine.textContent = '正在加载…';
  modal.showModal();
  syncThumbnails();
  try {
    const detail = item.file ? item : await current.detail(item);
    if (turn!==revision) return;
    selected = detail;
    $('info').textContent = current.name + '  ·  ' + detail.meta;
    applied = !!state?.success;
    if (current.kind === 'image' && !immediate) {
      // Preserve the thumbnail if the full-resolution preview cannot load.
      full = new Image();
      full.onload = () => { if (turn===revision && !saving) $('still').src=full.src; };
      full.src = detail.file;
    } else if (detail.preview) {
      clip.onerror = () => {
        clip.hidden = true;
        if (!saving && turn===revision) statusLine.textContent = '动态预览暂不可用，已显示封面。';
      };
      clip.poster = item.image;
      clip.preload = 'none';
      clip.src = detail.preview;
      clip.hidden = false;
      clip.muted = true;
      resumeClip = state ? state.resumeClip : !immediate;
      playPreview();
    }
    if (applied) apply.textContent = '返回本地库';
    else if(item.slug) apply.textContent='保存预览并应用';
    statusLine.textContent = '';
    apply.disabled = !detail.file;
    if (immediate && detail.file && modal.open) downloadSelected();
  } catch (e) {
    if (turn===revision) statusLine.textContent = e.message;
  } finally { remember(); }
}
async function downloadSelected() {
  if (applied) { modal.close(); send('library'); return; }
  if (saving || !selected?.file) return;
  const turn = ++revision;
  setBusy(true);
  resumeClip = false;
  clip.pause();
  statusLine.textContent = '正在连接下载服务器…';
  try {
    await request('save',selected.file,selected.title);
    if (turn!==revision) return;
    setBusy(false);
    applied = true;
    apply.textContent = '返回本地库';
    statusLine.textContent = '';
  } catch (e) {
    if (turn!==revision) return;
    setBusy(false);
    statusLine.textContent = e.message;
  } finally { remember(); }
}
apply.onclick = downloadSelected;
$('cancel').onclick = () => abort('detail');
modal.oncancel = e => { if (saving) e.preventDefault(); };
modal.onclose = () => {
  ++revision;
  abort('detail');
  if (full) {
    full.onload = null;
    full.removeAttribute('src');
    full = null;
  }
  selected = null;
  applied = false;
  stopVideo();
  $('still').removeAttribute('src');
  setBusy(false);
  mergeViewed();
  syncThumbnails();
  remember();
};
$('close').onclick = () => modal.close();
modal.onclick = e => {
  if (e.target!==modal || saving) return;
  const r = modal.getBoundingClientRect();
  if (e.clientX<r.left || e.clientX>r.right || e.clientY<r.top || e.clientY>r.bottom) modal.close();
};
$('source').onclick = () => {
  if (!selected || saving) return;
  if (selected.slug) {
    const slug=selected.slug;
    modal.close();
    send('space\t'+slug);
  } else send('open\t'+selected.url);
};
$('folder').onclick = () => send('folder');
$('prev').onclick = () => load(Math.max(1,page-1));
$('next').onclick = () => load(page+1);
$('reload').onclick = $('retry').onclick = () => load(page);
$('search').onsubmit = e => {
  e.preventDefault();
  const input=$('query').value.trim();
  if(/^https?:\/\//i.test(input)) {
    const site=input.match(/^https:\/\/(?:www\.)?wallpaperengine\.space(?:\/(?:zh-cn\/)?wallpaper\/([\w-]{1,220})\/?(?:[?#].*)?|\/(?:zh-cn\/?)?)?$/i);
    const media=input.match(/^https:\/\/media\.wallpaperengine\.space\/wallpapers\/(?:v\d+\/)?([\w-]{1,220})\.mp4$/);
    if(site || media) {
      $('query').value=query;
      if(media) viewed.add(input);
      const slug=(media||site)[1];
      const found=slug && spaceItems(true).find(it=>it.slug===slug);
      if(found) inspect(found);
      else send(slug?'space\t'+slug:'space');
    } else {
      $('query').setCustomValidity('支持 Wallpaper Engine Space 作品链接或公开 MP4 地址');
      $('query').reportValidity();
    }
    return;
  }
  const term=input.slice(0,80);
  if(waiting && page===1 && category==='all' && query===term) return;
  query=term;
  category = 'all';
  load(1);
};
$('query').oninput=()=>$('query').setCustomValidity('');
$('query').onsearch = () => {
  if (query && !$('query').value) { query=''; load(1); }
};
window.searchAlternative = value => {
  const term = String(value || '').replace(/\s+/g,' ').trim().slice(0,80).replace(/[\ud800-\udbff]$/,'');
  if (!term) {
    if (!results.length && !pending.size) load(1);
    return;
  }
  if (modal.open) {
    modal.addEventListener('close', () => window.searchAlternative(term), {once:true});
    if (!saving) modal.close();
    return;
  }
  channel='video';
  category = 'all';
  query = $('query').value = term;
  load(1);
};
document.addEventListener('keydown',e => {
  if (e.ctrlKey && !e.altKey && (e.key==='Tab' || /^[123]$/.test(e.key))) {
    e.preventDefault();
    send('tab:' + (e.key==='Tab' ? (e.shiftKey ? 0 : 2) : Number(e.key)-1));
    return;
  }
  if (modal.open) return;
  if (e.ctrlKey && e.key.toLowerCase()==='f') {
    e.preventDefault();
    $('query').select();
  } else if (e.key==='Escape' && document.activeElement!==$('query')) send('library');
});
document.addEventListener('visibilitychange',() => {
  syncThumbnails();
  if (document.hidden) pausePreview(); else playPreview();
});
send('ready');
