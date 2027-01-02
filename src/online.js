// Only the bundled providers request text. No remote markup is inserted.
const $ = id => document.getElementById(id);
const send = data => window.chrome.webview.postMessage(data);
const pending = new Map();
// Share the initial source responses across media filters.
const pageLists = new Map();
const modal = $('preview'), clip = $('clip'), apply = $('apply'), statusLine = $('status');
let seq=0, revision=0, generation=0, channel='all', category='all', query='', page=1;
let selected=null, saving=false, full=null, applied=false, inactive=false, resumeClip=false;
let results=[], more=[], waiting=0, failures=[], publishTimer=0;
// Retain a moving window of lightweight results, and render only nearby rows.
const grid=$('grid'), scrollBox=$('scroll');
let batches=[], skipped=0, retryBatch=null, extending=false;
let lastPages={};
let columns=1, rowHeight=0, firstTile=-1, lastTile=-1;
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
  if(entries.length) {
    batches[0].count+=entries.length;
    render([...results,...entries]);
  }
}
function spaceItems(unfiltered=false) {
  if (!unfiltered && channel==='image') return [];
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
  const state={channel,category,query,draft:$('query').value,page,results,more,batches,skipped,lastPages,
    scroll:scrollBox.scrollTop,selected,resumeClip,success:applied};
  // Never leave a hidden WebView alive because an oversized state was refused.
  let json=JSON.stringify(state);
  if (json.length>1048500) json=JSON.stringify({...state,results:[],batches:[]});
  send('restore\t'+json);
}
function restore(json) {
  if (!json) { load(1); return; }
  const state=JSON.parse(json);
  channel=state.channel;
  category=state.category;
  query=state.query;
  $('query').value=state.draft;
  if (!state.results.length) {load(1);return;}
  startFeed(false);
  ({page,more,batches,skipped,lastPages}=state);
  const initial=batches[0];
  if(initial.number===1) {
    const first=state.results.slice(0,initial.count);
    for (const p of providers) {
      const items=first.filter(item=>item.source===p.name);
      if (items.length) pageLists.set(p.name,Promise.resolve({items,hasNext:initial.more.includes(p.name)}));
    }
  }
  render(state.results,state.scroll);
  updateWindow();
  if (state.selected) inspect(state.selected,state);
  else nearEdge();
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
    if (task.started) send(task.kind==='get'?'abort\t'+id:'cancel');
    task.reject(new Error('已取消'));
  }
}
// Keep one of the four native text slots free for the selected detail.
function dispatchLists() {
  let active=0;
  for (const t of pending.values()) if(t.group==='list' && t.started) ++active;
  for (const t of pending.values()) {
    if(active>=3) break;
    if(t.group==='list' && !t.started) {
      t.started=true;
      ++active;
      send(t.message);
    }
  }
}
function request(kind,url,title='',group='detail') {
  return new Promise((resolve,reject)=>{
    const id=++seq;
    const message=[kind,id,url,title.replace(/[\t\r\n]/g,' ')].join('\t');
    pending.set(id,{kind,group,resolve,reject,message,started:group!=='list'});
    if(group==='list') dispatchLists();
    else send(message);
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
  if (data==='show') { inactive=false; syncThumbnails(); playPreview(); nearEdge(); return; }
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
  if(task.group==='list') dispatchLists();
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
    load(1,true);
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
  entry.cardUrl=item.url;
  entry.thumb=img;
  quick.className = 'quick';
  const action=item.slug?'保存预览并应用':'下载并应用';
  quick.setAttribute('aria-label',action+' '+item.title);
  quick.append(icon('M12 3v12 M7 10l5 5 5-5 M4 15v5h16v-5'),action);
  quick.onclick = () => inspect(item, null, true);
  entry.append(btn, quick);
  return entry;
}

function startFeed(reuse) {
  if(!reuse || page!==1 || extending) {
    reuse=false;
    pageLists.clear();
    abort('list');
  }
  clearTimeout(publishTimer);
  publishTimer=0;
  batches=[];
  lastPages={};
  skipped=0;
  more=[];
  page=1;
  tabs();
  thumbnails.disconnect();
  scrollBox.scrollTop=0;
  $('tail').hidden=$('retry').hidden=true;
  $('hint').textContent='正在加载…';
  $('hint').title=$('count').title='';
  const kept=reuse
    ? results.filter(item=>channel==='all' || channel===item.kind) : [];
  render(kept);
  syncThumbnails();
}

// The outer grid keeps its full scroll height. Only reconcile the rows around
// the viewport so a long scroll never retains hundreds of decoded thumbnails.
function reconcile(begin,end,lead) {
  // Removing expired nodes first avoids moving or defocusing every retained
  // button on a one-row scroll.
  const kept=new Set(results.slice(begin,end).map(item=>item.url));
  const nodes=new Map();
  for(const node of Array.from(grid.children)) {
    if(kept.has(node.cardUrl)) nodes.set(node.cardUrl,node);
    else {
      thumbnails.unobserve(node.thumb);
      node.remove();
    }
  }
  let cursor=grid.firstElementChild;
  for(let i=begin;i<end;++i) {
    const item=results[i];
    const node=nodes.get(item.url)||tile(item);
    node.style.gridColumnStart=i===begin && lead ? String(lead+1) : '';
    if(node!==cursor) grid.insertBefore(node,cursor);
    cursor=node.nextElementSibling;
  }
  firstTile=begin;
  lastTile=end;
}
function measure() {
  if (!results.length || !grid.clientWidth) {rowHeight=0;return;}
  if (!grid.firstElementChild) reconcile(0,1,0);
  const style=getComputedStyle(grid);
  columns=style.gridTemplateColumns.split(' ').length;
  rowHeight=grid.firstElementChild.getBoundingClientRect().height+parseFloat(style.rowGap);
}
function updateWindow(top=scrollBox.scrollTop,force=false) {
  const lead=skipped%columns;
  const rows=Math.ceil((results.length+lead)/columns);
  const start=rowHeight ? Math.max(0,Math.min(rows,Math.floor(top/rowHeight))-2) : 0;
  const end=rowHeight ? Math.min(rows,Math.ceil((top+scrollBox.clientHeight)/rowHeight)+2) : Math.min(rows,32);
  const begin=Math.max(0,start*columns-lead), stop=Math.min(results.length,end*columns-lead);
  if (!force && firstTile===begin && lastTile===stop) return;
  grid.style.paddingTop=start*rowHeight+'px';
  grid.style.paddingBottom=(rows-end)*rowHeight+'px';
  reconcile(begin,stop,start===0?lead:0);
}
function render(items,top=scrollBox.scrollTop) {
  results=items;
  $('message').hidden=!!items.length;
  $('count').textContent=items.length ? '已加载 '+(skipped+items.length)+' 款' : '';
  $('count').title=failures.join('\n');
  if (!rowHeight) measure();
  updateWindow(top,true);
  if (scrollBox.scrollTop!==top) scrollBox.scrollTop=top;
}
function resizeGrid() {
  const index=rowHeight ? Math.floor(scrollBox.scrollTop/rowHeight)*columns-skipped%columns : 0;
  const fraction=rowHeight ? scrollBox.scrollTop%rowHeight/rowHeight : 0;
  measure();
  const top=Math.max(0,Math.floor((index+skipped%columns)/columns)+fraction)*rowHeight;
  updateWindow(top,true);
  scrollBox.scrollTop=top;
  nearEdge();
}
new ResizeObserver(resizeGrid).observe(scrollBox);
scrollBox.onscroll=()=>{updateWindow();nearEdge();};
function nearEdge() {
  if (waiting || !rowHeight || !results.length || inactive || document.hidden || modal.open) return;
  const margin=Math.max(rowHeight*2,scrollBox.clientHeight*1.25);
  if (scrollBox.scrollTop<margin && batches[0]?.number>1 && !retryBatch?.back)
    load(batches[0].number-1,false,true);
  else if (more.length && (!retryBatch || retryBatch.back) &&
           scrollBox.scrollHeight-scrollBox.clientHeight-scrollBox.scrollTop<margin)
    load(page+1);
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
  if(number===1 && pageLists.has(p.name)) return pageLists.get(p.name);
  const native=Object.hasOwn(p.categories,category);
  const keyword=query || (native?'':category==='pixel'?'pixel art':category);
  const task=p.list(native?category:'all',keyword,number).then(rows=>({
    items:rows.map(item=>({...item,source:p.name,kind:p.kind})),
    hasNext:!!rows.hasNext
  }));
  if (number===1) {
    pageLists.set(p.name,task);
    task.catch(()=>{if(pageLists.get(p.name)===task) pageLists.delete(p.name);});
  }
  return task;
}

// Keep whole provider batches for back-scrolling. When distant results leave
// the window, shift by complete grid rows to keep the same card under the mouse.
function commitBatch(batch,items,back) {
  const old=skipped;
  if (back) {
    skipped=batch.number===1 ? 0 : Math.max(0,skipped-batch.count);
    batches.unshift(batch);
  } else batches.push(batch);
  while (items.length>520 && batches.length>2) {
    if (back) {
      const last=batches.at(-1);
      if (items.length-last.count<180) break;
      batches.pop();
      items=items.slice(0,items.length-last.count);
    } else {
      const first=batches[0];
      if (items.length-first.count<180 || scrollBox.scrollTop<((first.count/columns)*rowHeight+scrollBox.clientHeight*2)) break;
      batches.shift();
      skipped+=first.count;
      items=items.slice(first.count);
    }
  }
  page=batches.at(-1).number;
  more=batches.at(-1).more;
  const shift=Math.floor(old/columns)-Math.floor(skipped/columns);
  render(items,Math.max(0,scrollBox.scrollTop+shift*rowHeight));
}

function load(number,reuse=false,back=false) {
  const initial=number===1 && !back;
  const turn=++generation;
  retryBatch=null;
  failures=[];
  if(initial) startFeed(reuse);
  extending=!initial;
  const active=providers.filter(p=>(channel==='all' || channel===p.kind) &&
    (initial || (back ? number<=(lastPages[p.name] ?? Infinity) : more.includes(p.name))));
  const groups=active.map(()=>[]), next=[];
  // A later batch can only append to existing results. Ignore sites that
  // incorrectly repeat their last page even though they advertise "next".
  const base=initial ? [] : results;
  const seen=new Set(base.map(item=>item.url));
  waiting=active.length;
  $('again').hidden=true;
  $('tail').hidden=initial || back;
  $('loading').textContent='正在加载…';
  $('loading').title='';
  function publish() {
    if(turn!==generation) return;
    publishTimer=0;
    const incoming=interleave(number===1 ? [...groups,spaceItems()] : groups)
      .filter(item=>!seen.has(item.url));
    if(!back && results.length>base.length &&
       (scrollBox.scrollTop || grid.matches(':hover,:focus-within') || modal.open)) {
      // Never reorder visible cards as slower hosts finish responding.
      const end=Math.max(12,rowHeight ? Math.ceil((scrollBox.scrollTop+scrollBox.clientHeight)/rowHeight)*columns : 0);
      const keep=results.slice(base.length,end);
      const locked=new Set(keep.map(item=>item.url));
      incoming.splice(0,incoming.length,...keep,...incoming.filter(item=>!locked.has(item.url)));
    }
    const items=back ? [...incoming,...base] : [...base,...incoming];
    if(waiting) {
      if(items.length && !back) render(items);
      return;
    }
    extending=false;
    $('tail').hidden=true;
    if(incoming.length) {
      const following=back ? active.filter(p=>number<(lastPages[p.name] ?? Infinity)).map(p=>p.name) : next;
      commitBatch({number,count:incoming.length,more:following},items,back);
    } else if(!initial) {
      if(failures.length) {
        retryBatch={number,back};
        $('tail').classList.toggle('back',back);
        $('tail').hidden=$('again').hidden=false;
        $('loading').textContent='加载失败';
        $('loading').title=failures.join('\n');
      } else if (back) batches[0].number=1;
      else more=batches.at(-1).more=[];
      $('count').title=failures.join('\n');
    } else {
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
    nearEdge();
  }
  if (!active.length) {publish();return;}
  active.forEach(async (p,index)=>{
    try {
      const rows=await listFor(p,number);
      if(turn!==generation) return;
      groups[index]=rows.items;
      if(rows.hasNext && (initial || rows.items.some(item=>!seen.has(item.url)))) next.push(p.name);
      else if(!back) lastPages[p.name]=number;
    } catch(e) {
      if(turn===generation) failures.push(p.name+' · '+e.message);
    } finally {
      if(turn===generation) {
        --waiting;
        if(!waiting) {clearTimeout(publishTimer);publish();}
        else if(!publishTimer && !back) publishTimer=setTimeout(publish,240);
      } else if(inactive) remember();
    }
  });
  if(initial && spaceItems().length) publishTimer=setTimeout(publish,600);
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
  $('credit').hidden=!item.credit;
  $('credit').textContent=item.credit ? '图片来源 · '+item.source+' ↗' : '';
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
      full.onload = () => {
        if (turn!==revision || saving) return;
        $('still').src=full.src;
        if (detail.credit) $('info').textContent=current.name+'  ·  '+full.naturalWidth+'×'+full.naturalHeight;
      };
      full.src = detail.sample && $('stage').clientWidth*window.devicePixelRatio<=1280 ? detail.sample : detail.file;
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
  nearEdge();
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
$('credit').onclick = () => {if(selected?.credit) send('open\t'+selected.credit);};
$('again').onclick = () => {
  if(retryBatch) load(retryBatch.number,false,retryBatch.back);
};
$('reload').onclick = $('retry').onclick = () => load(1);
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
  if (e.ctrlKey && !e.altKey && (e.key==='Tab' || /^[1234]$/.test(e.key))) {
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
  if (document.hidden) pausePreview(); else {playPreview();nearEdge();}
});
send('ready');
