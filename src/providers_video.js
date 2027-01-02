// Two public WordPress catalogs. Only parse card fields and published desktop
// download links. No embedded players, remote scripts or suggested results.
function createVideoProviders({queryText,titleText,info,notAvailable}) {
  const waves='https://wallpaperwaves.com';
  const live='https://livewallpapers4free.com';
  const categories={all:'全部',anime:'动漫',games:'游戏',car:'汽车',fantasy:'奇幻',
                    abstract:'抽象',animals:'动物','4k':'4K'};

  // Both catalogs index the full name. Searching for FGO on Wallpaper Waves
  // returns a "no results" grid populated with unrelated recommendations.
  function path(base,query,page) {
    const term=queryText(query);
    const s=/^(?:fgo|fate[\s/-]+grand[\s-]+order)$/i.test(term) ? 'fate grand order' : term;
    return (s ? '/' : base) + (page>1 ? 'page/'+page+'/' : '') + (s ? '?'+new URLSearchParams({s}) : '');
  }
  function upload(url,origin,pattern) {
    const prefix=origin+'/wp-content/uploads/';
    if (url?.startsWith(prefix) && pattern.test(url.slice(prefix.length))) return url;
  }
  function preview(html,origin) {
    const src=html.match(/<source\b[^>]*?\ssrc="([^"]+\.mp4)"/i)?.[1];
    return upload(src,origin,/^\d{4}\/\d{2}\/[\w.-]+\.mp4$/i);
  }
  function cards(html,origin,parse) {
    const seen=new Set(), rows=[];
    for (const [card] of html.matchAll(/<article\b[^>]*>[\s\S]*?<\/article>/gi)) {
      const item=parse(card);
      if (!item || seen.has(item.url)) continue;
      // These feeds have no structured rating. Exclude explicit tags before
      // loading any thumbnail, without confusing the Nissan R34 with Rule 34.
      if (/\b(?:nsfw|nude|naked|hentai|porn|rule[- ]?34|loli|shota)\b/i.test(card) ||
          (/\br34\b/i.test(item.url) && !/\b(?:nissan|skyline|gt-?r|cars?|vehicle)\b/i.test(card))) continue;
      const src=card.match(/<img\b[^>]*?\ssrc="([^"]+)"/i)?.[1];
      const image=upload(src,origin,/^\d{4}\/\d{2}\/[\w.-]+\.(?:jpe?g|webp|png)$/i);
      const title=titleText(item.title).replace(/\s+(?:[–—-]\s+)?(?:Free\s+)?Live Wallpaper$/i,'').trim();
      if (!title || !image) continue;
      seen.add(item.url);
      rows.push({...item,title,image});
    }
    rows.hasNext=/<a\s[^>]*?\bclass="next page-numbers"/i.test(html);
    return rows;
  }

  const wavesCategories={car:'vehicle',animals:'animal',pixel:'pixel-art'};
  const wallpaperWaves={
    name:'Wallpaper Waves', kind:'video',
    categories:{...categories,landscape:'风景',pixel:'像素'},
    async list(category='all', query='', page=1) {
      const base=category==='all' ? '/' : category==='4k' ? '/resolution/3840x2160/'
        : '/category/'+(wavesCategories[category] || category)+'/';
      const html=await getText(waves+path(base,query,page));
      return cards(html.split('class="ww2-search-empty"',1)[0],waves,card=>{
        const url=card.match(/\shref="(https:\/\/wallpaperwaves\.com\/[\w-]+\/[\w-]+-live-wallpaper\/)"/i)?.[1];
        const title=card.match(/<h3 class="ww2-card-title">([^<]+)</i)?.[1];
        const resolution=card.match(/\/resolution\/(\d+x\d+)\//i)?.[1];
        if (url && title) return {url,title,meta:info(resolution) || 'MP4'};
      });
    },
    async detail(item) {
      const html=await getText(item.url,'detail');
      const file=html.match(/<a\b[^>]*?\shref="(https:\/\/wallpaperwaves\.com\/ww2-download\.php\?post=\d+)"/i)?.[1];
      if (!file) throw Error(notAvailable);
      const mb=html.match(/<span>FILE SIZE<\/span>\s*<strong>([\d.]+) MB</i)?.[1];
      return {...item,file,preview:preview(html,waves),meta:info(item.meta,mb)};
    }
  };

  const liveWallpapers={
    name:'LiveWallpapers4Free',kind:'video',
    categories:{...categories,nature:'自然'},
    async list(category='all', query='', page=1) {
      const base=category==='all' ? '/' : category==='4k' ? '/category/4k/'
        : '/category/'+(category==='car' ? 'cars' : category)+'-live-wallpapers/';
      const html=await getText(live+path(base,query,page));
      // Ignore the homepage's repeated "Trending" carousels above the main grid.
      const start=html.indexOf('id="recent-content"');
      return cards(html.slice(Math.max(0,start)),live,card=>{
        const url=card.match(/\shref="(https:\/\/livewallpapers4free\.com\/[\w-]+\/)"/i)?.[1];
        const title=card.match(/<h[23] class="ev-card-title">([^<]+)</i)?.[1];
        const badge=card.match(/class="ev-resolution-badge" title="([\dA-Z, ]+)"/i)?.[1];
        if (url && title) return {url,title,meta:badge?.includes('4K') ? '4K' : badge || 'MP4'};
      });
    },
    async detail(item) {
      const html=await getText(item.url,'detail');
      // Prefer the published UHD desktop version over the optional 8K export.
      // Require an MP4 filename in the same link to exclude archives and ads.
      let best;
      for (const [,size,width,height,anchor] of html.matchAll(
        /data-ev-resolution="((\d+)x(\d+))">\s*(<a\b[^>]*>[\s\S]*?<\/a>)/gi)) {
        const file=anchor.match(/\shref="(https:\/\/livewallpapers4free\.com\/download\/\d+\/)"/i)?.[1];
        const area=width*height;
        if (!file || +width<=+height || !/class="screen-reader-text">[^<]+\.mp4\s*</i.test(anchor)) continue;
        if (!best || area>best.area || size==='3840x2160') best={file,size,area};
        if (size==='3840x2160') break;
      }
      if (!best) throw Error(notAvailable);
      return {...item,file:best.file,preview:preview(html,live),meta:info(best.size)};
    }
  };
  return [wallpaperWaves,liveWallpapers];
}
