// Synthetic API responses only. Run with node tests/providers_images.cjs.
const assert=require('node:assert/strict');
const fs=require('node:fs'), path=require('node:path'), vm=require('node:vm');
const source=['providers_images','providers_video','providers']
  .map(name=>fs.readFileSync(path.join(__dirname,'../src/'+name+'.js'),'utf8')).join('\n');
let response, request;
const providers=vm.runInNewContext(source+'\nproviders',{
  URLSearchParams,getText:async url=>{request=new URL(url);return response;}
});
const find=name=>providers.find(p=>p.name===name);
const [safe,konachan,nasa]=['Safebooru','Konachan','NASA'].map(find);

async function illustrationChecks() {
  const id=123, key='a'.repeat(40);
  const post={id,status:'active',tags:'scenery sunset wallpaper',rating:'general',
    width:2560,height:1440,file_url:'https://safebooru.org/images/5/'+key+'.jpg',
    preview_url:'https://safebooru.org/thumbnails/5/thumbnail_'+key+'.jpg'};
  response=JSON.stringify([post,{...post,rating:'sensitive'},{...post,tags:'swimsuit'},
    {...post,status:'pending'},{...post,width:1280},{...post,height:2800},
    {...post,file_url:post.file_url.replace('.org/','.org.evil.invalid/')},
    {...post,preview_url:post.preview_url.replace('/5/','/6/')}]);
  const rows=await safe.list('all','命运冠位指定',2);
  assert.equal(request.origin,'https://safebooru.org');
  assert.equal(request.searchParams.get('pid'),'1');
  assert.match(request.searchParams.get('tags'),/^rating:general .* fate\/grand_order$/);
  assert.equal(rows.length,1);
  assert.equal(rows[0].file,post.file_url);
  assert.equal(rows[0].meta,'2560×1440');
  assert.equal(rows.hasNext,false);
  assert.equal(await safe.detail(rows[0]),rows[0]);
  assert.equal((await safe.list('4k')).length,0);
  assert.match(request.searchParams.get('tags'),/width:>=3840 height:>=2160/);
  assert.equal((await safe.list('all','sunset'))[0].title,rows[0].title);
  response='';
  assert.equal((await safe.list('all','伊蕾娜')).length,0);
  assert.match(request.searchParams.get('tags'),/elaina_\(majo_no_tabitabi\)/);
  request=null;
  assert.equal((await safe.list('all','-rating:general')).length,0);
  assert.equal(request,null);

  const md5='b'.repeat(32);
  const landscape={...post,md5,tags:'scenic no_humans city',rating:'s',
    file_url:'https://konachan.net/image/'+md5+'/Konachan.com%20-%20'+id+'%20city.png',
    preview_url:'https://konachan.net/data/preview/bb/bb/'+md5+'.jpg'};
  response=JSON.stringify([landscape,{...landscape,rating:'q'},{...landscape,tags:'scenic'},
    {...landscape,tags:'no_humans gore'},{...landscape,preview_url:'https://example.org/image.jpg'},
    {...landscape,file_url:landscape.file_url.replace('city','foo%2Fbar')},
    {...landscape,file_url:landscape.file_url.replace('city','test/Konachan.com_test')},
    {...landscape,file_url:landscape.file_url.replace('city','x'.repeat(600))}]);
  const scenes=await konachan.list('nature','',2);
  assert.equal(request.origin,'https://konachan.net');
  assert.equal(request.searchParams.get('page'),'2');
  assert.equal(request.searchParams.get('tags'),'rating:safe order:score no_humans nature');
  assert.equal(scenes.length,1);
  assert.equal(scenes[0].url,'https://konachan.net/post/show/'+id);
  assert.equal(scenes[0].file,landscape.file_url);
  assert.equal(scenes[0].image,landscape.preview_url);
  response=JSON.stringify(Array.from({length:24},()=>({...landscape,rating:'q'})));
  const filtered=await konachan.list();
  assert.equal(filtered.length,0);
  assert(filtered.hasNext); // More upstream data, even when the current batch was filtered out.
  response='{"success":false}';
  await assert.rejects(safe.list(),/Safebooru/);
  await assert.rejects(konachan.list(),/Konachan/);
}

async function spaceChecks() {
  const base='https://images-assets.nasa.gov/image/EX1/EX1~';
  const link=(name,width,height)=>({render:'image',href:base+name+'.jpg',width,height,size:1048576});
  const thumb=link('thumb',640,360), medium=link('medium',1280,720);
  const large=link('large',1920,1080), orig=link('orig',3840,2160);
  const item={data:[{media_type:'image',nasa_id:'EX1',title:'Stars &amp; Space'}],
    links:[large,medium,orig,thumb]};
  request=null;
  assert.equal((await nasa.list('all','fgo')).length,0);
  assert.equal(request,null);
  response=JSON.stringify({collection:{metadata:{total_hits:49},items:[item,
    {...item,links:[thumb,{...orig,href:'https://example.org/EX1~orig.jpg'}]},
    {...item,links:[thumb,medium]}, {...item,links:[thumb,{...orig,height:4096}]},
    {...item,links:[orig,{...thumb,href:'https://images-assets.nasa.gov.evil.invalid/a.jpg'}]}]}});
  const results=await nasa.list('space','',2);
  assert.equal(request.origin,'https://images-api.nasa.gov');
  assert.equal(request.searchParams.get('q'),'nebula');
  assert.equal(request.searchParams.get('page'),'2');
  assert.equal(results.length,1);
  assert(results.hasNext);
  assert.equal(results[0].title,'Stars & Space');
  assert.equal(results[0].image,thumb.href);
  assert.equal(results[0].sample,medium.href);
  assert.equal(results[0].file,orig.href);
  assert.equal(results[0].meta,'3840×2160 · 1.0 MB');
  response=JSON.stringify({collection:{metadata:{total_hits:1},items:[{...item,links:[thumb,large]}]}});
  const fallback=await nasa.list('all','银河');
  assert.equal(request.searchParams.get('q'),'milky way');
  assert.equal(fallback[0].file,large.href);
  assert.equal(fallback.hasNext,false);
  response='{}';
  await assert.rejects(nasa.list(),/NASA/);
}
(async()=>{
  await illustrationChecks();
  await spaceChecks();
  console.log('Image provider checks passed.');
})().catch(error=>{console.error(error);process.exitCode=1;});
