// These public JSON APIs include thumbnails and original image URLs. Never
// follow a user-supplied source link, including those in an artist's metadata.
function createImageProviders({queryText,titleText,common,info}) {
  const limit=24;
  const desktop=({width,height},uhd=false)=>Number.isInteger(width) && Number.isInteger(height) &&
    width>=(uhd?3840:1920) && height>=(uhd?2160:1080) && width>=height*1.25 && width<=height*4;
  const meta=({width,height},bytes)=>info(width+'x'+height,bytes>0?(bytes/1048576).toFixed(1):'');
  const empty=()=>Object.assign([],{hasNext:false});
  const unavailable=name=>Error(name+' 暂时无法提供列表，请稍后再试。');

  const aliases=new Map([
    ['fgo','fate/grand_order'], ['fate grand order','fate/grand_order'],
    ['fate/grand order','fate/grand_order'], ['elaina','elaina_(majo_no_tabitabi)'],
    ['wandering witch','majo_no_tabitabi'], ['honkai star rail','honkai:_star_rail'],
    ['cherry blossom','cherry_blossoms'], ['mountains','mountain'],
    ['games','game_cg'], ['animals','animal'], ['lofi','lo-fi']
  ]);
  // Search for one literal tag. A query cannot introduce another rating,
  // exclusion, sort order or any of the sites' other search operators.
  function tagFor(term) {
    const q=queryText(term).toLowerCase();
    return aliases.get(q) || (/^[a-z0-9][a-z0-9_ /()-]*$/.test(q)?q.replace(/\s+/g,'_'):'');
  }
  const unsafe=/(?:^|[\s_])(?:nsfw|nude|naked|loli|shota|bikini|swimsuit|underwear|panties|lingerie|bra|breasts|cleavage|ass|nipples?|pantyshot|see-through|suggestive|bondage|gore|blood)(?:[\s_]|$)/i;
  const themes=['elaina_(majo_no_tabitabi)','fate/grand_order','genshin_impact','honkai:_star_rail',
    'hatsune_miku','arknights','frieren','wuthering_waves','pokemon','touhou',
    'landscape','cityscape','cherry_blossoms','sunset','sunrise','starry_sky',
    'moon','stars','clouds','sky','night','city','water','flowers','forest','mountain',
    'snow','rain','space','ocean','beach','cat','bird','train','car','pixel_art'];
  function label(tags,id) {
    // Keep local filenames stable across different queries for the same artwork.
    const words=new Set(tags.split(' '));
    if (words.has('starry_sky')) words.delete('sky');
    const title=themes.filter(word=>words.has(word)).slice(0,3)
      .map(word=>word.replace(/_\(.*\)$/,'').replace(/_/g,' ')
      .replace(/\b[a-z]/g,letter=>letter.toUpperCase())).join(' · ');
    return (title || '插画')+' · '+id;
  }
  function safeFile(entry) {
    const m=entry.file_url?.match(/^https:\/\/safebooru\.org\/images\/(\d+)\/([a-f0-9]{32,40})\.(?:jpe?g|png|webp)$/);
    if (!m || entry.preview_url!=='https://safebooru.org/thumbnails/'+m[1]+'/thumbnail_'+m[2]+'.jpg') return;
    return 'https://safebooru.org/index.php?page=post&s=view&id='+entry.id;
  }
  function scenicFile(entry) {
    const {md5,id,file_url:file,preview_url:image}=entry;
    const prefix='https://konachan.net/image/'+md5+'/Konachan.com%20-%20'+id+'%20';
    if (typeof md5!=='string' || !/^[a-f0-9]{32}$/.test(md5) || file.length>480 ||
        !file.startsWith(prefix) ||
        !/^(?:[a-zA-Z0-9_.~-]|%[0-9a-fA-F]{2})+\.(?:jpg|png)$/.test(file.slice(prefix.length)) ||
        /%2f|%5c|%25|\.\./i.test(file) ||
        image!=='https://konachan.net/data/preview/'+md5.slice(0,2)+'/'+md5.slice(2,4)+'/'+md5+'.jpg') return;
    return 'https://konachan.net/post/show/'+id;
  }
  function illustrations(scenic) {
    const name=scenic?'Konachan':'Safebooru';
    return {
      name,kind:'image',categories:{...common,'4k':'4K',pixel:'像素',animals:'动物'},
      async list(category='all',query='',page=1) {
        const uhd=category==='4k';
        let tag=tagFor(query || category);
        if (!tag) return empty();
        if (tag==='anime' || tag==='all' || uhd) tag=scenic?'scenic':'wallpaper';
        const width=uhd?3840:1920, height=uhd?2160:1080;
        // Konachan's .net feed is additionally restricted to non-character
        // backgrounds. Check both the rating and tag again in the response.
        const endpoint=scenic?'https://konachan.net/post.json?':'https://safebooru.org/index.php?';
        const args=scenic ? {limit,page,tags:'rating:safe order:score no_humans '+(uhd?'width:>=3840':tag)}
          : {page:'dapi',s:'post',q:'index',json:1,limit,pid:page-1,
             tags:'rating:general width:>='+width+' height:>='+height+' '+tag};
        const raw=await getText(endpoint+new URLSearchParams(args));
        if (!raw.trim() && !scenic) return empty(); // Safebooru returns a blank body for zero hits.
        const entries=JSON.parse(raw);
        if (!Array.isArray(entries)) throw unavailable(name);
        const result=[];
        for (const entry of entries.slice(0,limit)) {
          if (!entry || !Number.isSafeInteger(entry.id) || entry.id<1 || entry.status!=='active' ||
              entry.rating!==(scenic?'s':'general') || !desktop(entry,uhd) ||
              typeof entry.tags!=='string' || typeof entry.file_url!=='string' || unsafe.test(entry.tags) ||
              (scenic && !/(?:^| )no_humans(?: |$)/.test(entry.tags))) continue;
          const url=scenic?scenicFile(entry):safeFile(entry);
          if (!url) continue;
          result.push({url,title:label(entry.tags,entry.id),image:entry.preview_url,file:entry.file_url,
                       meta:meta(entry,entry.file_size)});
        }
        result.hasNext=entries.length===limit;
        return result;
      },
      async detail(item) {return item;}
    };
  }

  const spaceTerms=new Map([
    ['space','nebula'], ['nasa','galaxy'], ['starry sky','milky way'],
    ['universe','galaxy'], ['星云','nebula'], ['星系','galaxy'],
    ['极光','aurora'], ['火星','mars'], ['土星','saturn'], ['木星','jupiter']
  ]);
  const nasa={
    name:'NASA',kind:'image',categories:{all:'全部',space:'太空'},
    async list(category='all',query='',page=1) {
      const term=queryText(query || (category==='all'?'galaxy':category)).toLowerCase();
      const q=spaceTerms.get(term) || term;
      if (!/\b(?:nebula|galaxy|milky way|hubble|webb|moon|earth|mars|saturn|jupiter|aurora|orion|andromeda|solar system|eclipse|spacecraft|astronaut|rocket|supernova)\b/.test(q)) return empty();
      const args=new URLSearchParams({q,media_type:'image',page,page_size:limit});
      const {collection}=JSON.parse(await getText('https://images-api.nasa.gov/search?'+args));
      if (!Array.isArray(collection?.items)) throw unavailable('NASA');
      const result=[];
      for (const item of collection.items.slice(0,limit)) {
        const data=item?.data?.[0], id=data?.nasa_id;
        if (data?.media_type!=='image' || typeof data.title!=='string' ||
            typeof id!=='string' || !/^[\w-]{1,100}$/.test(id) || !Array.isArray(item.links)) continue;
        const base='https://images-assets.nasa.gov/image/'+id+'/'+id+'~';
        const asset=key=>item.links.find(link=>link?.render==='image' && link.href===base+key+'.jpg');
        const thumb=asset('thumb') || asset('small');
        const best=[asset('orig'),asset('large')].find(link=>link && desktop(link));
        const title=titleText(data.title);
        if (!thumb || !best || !title) continue;
        result.push({url:'https://images.nasa.gov/details/'+id,title,image:thumb.href,
                     file:best.href,sample:asset('medium')?.href,meta:meta(best,best.size)});
      }
      result.hasNext=page*limit<collection.metadata?.total_hits;
      return result;
    },
    async detail(item) {return item;}
  };
  return [illustrations(false),illustrations(true),nasa];
}
