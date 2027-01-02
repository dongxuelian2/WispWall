// Synthetic fixtures only. Run with node tests/providers_video.cjs.
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');

const source=['providers_video.js','providers_images.js','providers.js']
  .map(file=>fs.readFileSync(path.join(__dirname,'../src',file),'utf8')).join('\n');
let response,request,group;
const providers=vm.runInNewContext(source+'\nproviders',{
  URLSearchParams,
  getText(url,scope='list') { request=url; group=scope; return response; }
});
const next='<a class="next page-numbers" href="/page/2/">Next</a>';

async function waves() {
  const p=providers.find(p=>p.name==='Wallpaper Waves');
  const site='https://wallpaperwaves.com';
  const media=site+'/wp-content/uploads/2025/03/';
  const card='<article class="ww2-wallpaper-card"><a class="ww2-card-link"\n'+
    ' href="'+site+'/anime/stars-live-wallpaper/"><img src="'+media+'stars.webp">'+
    '<h3 class="ww2-card-title">\nStars &amp; Clouds Live Wallpaper</h3></a>'+
    '<a href="'+site+'/resolution/2560x1440/">QHD</a></article>';
  response=card+card+next+card.replace('stars-live','bad-live').replace(media,'https://example.org/')+
    card.replace(site,site+'.invalid');
  const list=await p.list('all','命运冠位指定',2);
  assert.equal(request,site+'/page/2/?s=fate+grand+order');
  assert.equal(list.length,1);
  assert.equal(list[0].title,'Stars & Clouds');
  assert.equal(list[0].meta,'2560×1440');
  assert.equal(list[0].image,media+'stars.webp');
  assert(list.hasNext);
  response='<div class="ww2-search-empty"></div>'+card;
  const empty=await p.list('all','foo & bar');
  assert.equal(request,site+'/?s=foo+%26+bar');
  assert(!empty.length && !empty.hasNext);
  await p.list('4k','',2);
  assert.equal(request,site+'/resolution/3840x2160/page/2/');
  await p.list('car');
  assert.equal(request,site+'/category/vehicle/');
  const file=site+'/ww2-download.php?post=1234';
  response='<source src="'+media+'stars-preview.mp4"><a href="'+file+'">Download</a>'+
    '<span>FILE SIZE</span>\n<strong>23.45 MB</strong>';
  const full=await p.detail(list[0]);
  assert.equal(group,'detail');
  assert.equal(request,site+'/anime/stars-live-wallpaper/');
  assert.equal(full.file,file);
  assert.equal(full.preview,media+'stars-preview.mp4');
  assert.equal(full.meta,'2560×1440 · 23.45 MB');
  response=response.replace('?post=1234','?post=1234&redirect=evil');
  await assert.rejects(p.detail(list[0]),/MP4/);
}

async function live() {
  const p=providers.find(p=>p.name==='LiveWallpapers4Free');
  const site='https://livewallpapers4free.com';
  const media=site+'/wp-content/uploads/2024/12/';
  const card='<article><a class="ev-card-link" href="'+site+'/sky/"><img src="'+media+'sky.jpg">'+
    '<span class="ev-resolution-badge" title="HD, 4K, 8K"></span>'+
    '<h2 class="ev-card-title">Sky &#8211; Live Wallpaper</h2></a></article>';
  response=card.replace('/sky/','/trending/')+'<div id="recent-content">'+card+card+
    card.replace('/sky/','/bad/').replace(media,media+'../')+
    card.replace('/sky/','/sky-nsfw/')+'</div>';
  const list=await p.list('anime','',2);
  assert.equal(request,site+'/category/anime-live-wallpapers/page/2/');
  assert.equal(list.length,1);
  assert.equal(list[0].title,'Sky');
  assert.equal(list[0].meta,'4K');
  assert(!list.hasNext);
  response=card+next;
  assert((await p.list('all',' FGO ')).hasNext);
  assert.equal(request,site+'/?s=fate+grand+order');
  await p.list('4k');
  assert.equal(request,site+'/category/4k/');
  const row=(size,id)=>'<div data-ev-resolution="'+size+'"><a href="'+site+'/download/'+id+'/">'+
    'Download<span class="screen-reader-text"> sky.mp4</span></a></div>';
  response='<source data-res="360p" src="'+media+'sky.mp4">'+
    row('1920x1080',1)+row('7680x4320',2)+row('3840x2160',3);
  const full=await p.detail(list[0]);
  assert.equal(group,'detail');
  assert.equal(request,site+'/sky/');
  assert.equal(full.file,site+'/download/3/');
  assert.equal(full.preview,media+'sky.mp4');
  assert.equal(full.meta,'3840×2160');
  response='<source src="https://example.org/sky.mp4">'+row('1920x1080',4);
  assert.equal((await p.detail(list[0])).preview,undefined);
  response=row('3840x2160',3).replace('.mp4','.zip')+row('1080x1920',1)+
    row('1920x1080',2).replace(site,site+'.invalid');
  await assert.rejects(p.detail(list[0]),/MP4/);
}

waves().then(live).catch(e=>{console.error(e);process.exitCode=1;});
