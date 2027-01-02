// The host fetches text from approved HTTPS origins. Never insert a site's HTML into
// the document. Only read known fields and accept the site's own media path shapes.
const providers = (() => {
  const motion = 'https://motionbgs.com';
  const hut = 'https://www.desktophut.com';
  const common = {all:'全部', anime:'动漫', nature:'自然', landscape:'风景', games:'游戏',
                  space:'太空', car:'汽车', fantasy:'奇幻'};
  const terms = new Map([
    ['伊蕾娜','elaina'], ['伊雷娜','elaina'], ['魔女之旅','wandering witch'],
    ['命运冠位指定','fgo'], ['命运/冠位指定','fgo'],
    ['魔女之旅 伊蕾娜','elaina'], ['原神','genshin impact'], ['星空','starry sky'],
    ['海洋','ocean'], ['森林','forest'], ['城市','city'], ['夜景','night'],
    ['赛博朋克','cyberpunk'], ['雨天','rain'], ['像素','pixel art'],
    ['动物','animals'], ['建筑','architecture'], ['抽象','abstract'], ['极简','minimalist'],
    ['银河','milky way'], ['月球','moon'], ['地球','earth'], ['宇宙','universe'],
    ['樱花','cherry blossom'], ['日落','sunset'], ['雪山','snow mountain'], ['山脉','mountains'],
    ['海滩','beach'], ['天空','sky'], ['雪景','snow'], ['火车','train'], ['街道','street'],
    ['鸣潮','wuthering waves'], ['崩坏星穹铁道','honkai star rail'], ['星穹铁道','honkai star rail'],
    ['明日方舟','arknights'], ['葬送的芙莉莲','frieren'], ['芙莉莲','frieren'], ['初音未来','hatsune miku'],
    ...Object.entries(common).slice(1).map(([key, label]) => [label, key])
  ]);
  const queryText = input => terms.get(input.trim()) || input.trim();
  const entities = {amp:'&', lt:'<', gt:'>', quot:'"', apos:"'", nbsp:' '};
  const titleText = input => input.replace(/&(amp|lt|gt|quot|apos|nbsp|#\d{1,7}|#x[\da-f]{1,6});/gi,
    (_, code) => {
      if (code[0] !== '#') return entities[code.toLowerCase()];
      const n = Number(code.slice(1).replace(/^x/i,'0x'));
      return n > 0 && n <= 0x10ffff && !(n >= 0xd800 && n <= 0xdfff) ? String.fromCodePoint(n) : '';
    }).replace(/[\s\x00-\x1f\u202a-\u202e\u2066-\u2069]+/g,' ').trim().slice(0,180);

  function cards(html, origin, parse) {
    const found = new Map();
    for (const [,attrs,content] of html.matchAll(/<a\s([^>]*)>([\s\S]*?)<\/a>/gi)) {
      const path = attrs.match(/(?:^|\s)href=["']?(\/[\w-]+)(?=["'\s]|$)/i)?.[1];
      if (!path || found.has(path)) continue;
      const item = parse(content);
      if (item?.title && item.image) found.set(path, {...item, url:origin + path});
    }
    return Array.from(found.values());
  }
  const info = (resolution, mb) => (resolution || '').replace('x','×') + (mb ? ' · ' + mb + ' MB' : '');
  const notAvailable = '此页没有可直接下载的桌面版 MP4，请在原站查看。';

  // Searches for e.g. "night" redirect to a tag whose pagination uses a
  // different URL. Remember its canonical slug, never follow arbitrary URLs.
  let lastSearch, lastTag;
  const motionBGs = {
    name:'MotionBGs', kind:'video',
    categories:{...common, rain:'雨天', night:'夜景', cyberpunk:'赛博朋克', '4k':'4K'},
    async list(category='all', query='', page=1) {
      // This index treats the slash in the title literally and has no FGO
      // abbreviation. DesktopHut, in contrast, indexes the abbreviation.
      const term = queryText(query);
      const q = /^(?:fgo|fate[\s/-]+grand[\s-]+order)$/i.test(term) ? 'fate/grand order' : term;
      const base = category === 'all' ? '/' : category === '4k' ? '/4k/' : '/tag:' + category + '/';
      const tag = q && page > 1 && lastSearch === q && lastTag;
      const path = q && !tag
        ? '/search?q=' + encodeURIComponent(q) + (page > 1 ? '&page=' + page : '')
        : (tag || base) + (page > 1 ? page + '/' : '');
      const html = await getText(motion + path);
      if (q && page === 1) {
        lastSearch = q;
        lastTag = html.match(/<link href=["']?https:\/\/motionbgs\.com(\/tag:[\w-]+\/)["']?\s+rel=["']?canonical/i)?.[1];
      }
      const result = cards(html, motion, content => {
        const label = content.match(/<span class=["']?ttl["']?>([^<]+)</i)?.[1];
        const thumb = content.match(/<img\b[^>]*?\ssrc=["']?(\/i\/c\/\d+x\d+\/media\/\d+\/[\w.-]+\.(?:jpg|webp))(?=["'\s>])/i)?.[1];
        if (!label || !thumb) return;
        const meta = content.match(/<span class=["']?frm["']?>\s*([\w ]+)</i)?.[1].trim();
        return {title:titleText(label), image:motion + thumb, meta:meta || 'MP4'};
      });
      result.hasNext = /\brel=["']?next\b|\bhref=["']?\/2\/|>\s*Next\s*<svg/i.test(html);
      return result;
    },
    async detail(item) {
      const html = await getText(item.url,'detail');
      const source = html.match(/<source\s+src=["']?(\/media\/\d+\/[\w.-]+\.mp4)(?=["'\s>])/i)?.[1];
      // Download the best published desktop size, never the short player clip.
      const links = [...html.matchAll(/<a\b[^>]*?\shref=["']?(\/dl\/(4k|hd)\/\d+)\/?["']?[\s>][\s\S]*?<\/a>/gi)];
      const best = links.find(link => link[2].toLowerCase() === '4k') || links[0];
      if (!best) throw Error(notAvailable);
      const resolution = best[0].match(/(\d+x\d+)\s+mp4/i)?.[1] || item.meta;
      const mb = best[0].match(/\(([\d.]+)\s*mb\)/i)?.[1];
      return {...item, preview:source && motion + source, file:motion + best[1] + '/', meta:info(resolution, mb)};
    }
  };

  const hutCategories = {all:'Animated-Wallpapers', car:'cars-motorcycles-live-wallpapers',
    fantasy:'sci-fi-fantasy-live-wallpapers', pixel:'pixel-art-live-wallpapers', lofi:'Lofi'};
  const desktopHut = {
    name:'DesktopHut', kind:'video',
    categories:{...common, pixel:'像素', abstract:'抽象', animals:'动物', lofi:'Lo-fi'},
    async list(category='all', query='', page=1) {
      // "Space" is a public search. Other categories use /category/... slugs.
      const q = queryText(query).replace(/[.\/\\?#]+/g, ' ').trim() || (category === 'space' ? 'space' : '');
      const slug = hutCategories[category] || category + '-live-wallpapers';
      const path = q ? '/search/' + encodeURIComponent(q) : '/category/' + slug;
      let html;
      try {
        html = await getText(hut + path + (page > 1 ? '?page=' + page : ''));
      } catch (error) {
        // The site's home feed can still be available during a temporary
        // category outage. Respect explicit denials, cancellation and limits.
        if (category!=='all' || q || page!==1 || !/\((?:50[0234]|12002|12007|12029|12030)\)/.test(error.message))
          throw error;
        html = await getText(hut+'/');
      }
      const result = cards(html, hut, content => {
        const resolution = content.match(/class="badge-res">\s*(\d+x\d+)\s*</)?.[1];
        if (!resolution) return; // WEB, scene archives and software are not wallpapers we can import.
        const label = content.match(/class="card-title">([^<]+)</)?.[1];
        const image = content.match(/<img\b[^>]*?\ssrc="(https:\/\/www\.desktophut\.com\/images\/[\w.-]+\.(?:webp|jpg|png))"/i)?.[1];
        if (!label || !image) return;
        const preview = content.match(/data-src="(https:\/\/media\.desktophut\.com\/previews\/[\w.-]+\.mp4)"/i)?.[1];
        return {title:titleText(label).replace(/\s+live wallpaper$/i,''), image, preview, meta:info(resolution)};
      });
      result.hasNext = /\brel="next"/i.test(html);
      return result;
    },
    async detail(item) {
      const html = await getText(item.url,'detail');
      const file = html.match(/<a\b[^>]*?\shref="(https:\/\/(?:media|www)\.desktophut\.com\/files\/[\w.-]+\.mp4)"/i)?.[1];
      if (!file) throw Error(notAvailable);
      const preview = html.match(/<source\s+src="(https:\/\/media\.desktophut\.com\/previews\/[\w.-]+\.mp4)"/i)?.[1];
      const stats = html.match(/MP4 Video · (\d+x\d+) · ([\d.]+) MB/i);
      return {...item, file, preview:preview || item.preview, meta:stats ? info(stats[1], stats[2]) : item.meta};
    }
  };

  const wallhaven = {
    name:'Wallhaven', kind:'image',
    categories:{...common, architecture:'建筑', minimalist:'极简', abstract:'抽象'},
    async list(category='all', query='', page=1) {
      const keyword = category === 'anime' || category === 'all' ? '' : category;
      const q = (keyword + ' ' + queryText(query)).trim();
      const args = new URLSearchParams({
        categories:category === 'anime' ? '010' : '111', purity:'100', atleast:'1920x1080',
        sorting:q ? 'relevance' : 'toplist', page
      });
      if (q) args.set('q', q);
      const response = JSON.parse(await getText('https://wallhaven.cc/api/v1/search?' + args));
      if (!Array.isArray(response.data) || !response.meta) throw Error('Wallhaven 暂时无法提供列表，请稍后再试。');
      const result = [];
      for (const entry of response.data) {
        const {id, url, path, resolution, file_size:size, purity, thumbs} = entry;
        if (purity !== 'sfw' || !/^[a-z0-9]{6}$/.test(id) || url !== 'https://wallhaven.cc/w/' + id ||
            !/^https:\/\/th\.wallhaven\.cc\/lg\/\w+\/[\w-]+\.jpg$/.test(thumbs?.large) ||
            !/^https:\/\/w\.wallhaven\.cc\/full\/\w+\/wallhaven-[\w-]+\.(?:jpg|png)$/.test(path)) continue;
        // Use a consistent local name even if reached by multiple paths or queries.
        const group = entry.category === 'anime' ? '动漫' : entry.category === 'people' ? '人物' : 'Wallhaven';
        const title = group + ' · ' + id;
        result.push({title, url, image:thumbs.large, file:path, meta:info(resolution, (size / 1048576).toFixed(1))});
      }
      result.hasNext = response.meta.current_page < response.meta.last_page;
      return result;
    },
    async detail(item) { return item; }
  };
  // This API publishes only the first N matches for a keyword. A missing
  // keyword is a 404, not a connection failure. Always link to the credit.
  const wallpapers = {
    name:'Wallpapers.com', kind:'image',
    categories:{...common, '4k':'4K'},
    async list(category='all',query='',page=1) {
      if (page!==1) return [];
      const key=queryText(query).toLowerCase() || (category==='all' ? '4k' : category);
      const slug=key==='fgo' ? 'fate-grand-order' : key.replace(/[\s/]+/g,'-');
      if (!/^[a-z0-9]+(?:-[a-z0-9]+)*$/.test(slug)) return [];
      let data;
      try {
        data=JSON.parse(await getText('https://wallpapers.com/api/v1/keyword/'+slug+'?limit=36'));
      } catch(e) {
        if (/\(404\)/.test(e.message)) return [];
        throw e;
      }
      if (!Array.isArray(data.items)) throw Error('暂时无法读取壁纸列表。');
      const items=[];
      for (const {type,thumb,high,url,title,alt,credit_url} of data.items) {
        if (type!=='wallpaper' || credit_url!=='https://wallpapers.com/' ||
            !/^https:\/\/wallpapers\.com\/wallpapers\/[\w-]+\.html$/.test(url) ||
            !/^https:\/\/wallpapers\.com\/images\/thumbnail\/[\w-]+\.(jpg|png|webp)$/.test(thumb) ||
            !/^https:\/\/wallpapers\.com\/images\/high\/[\w-]+\.(jpg|png|webp)$/.test(high)) continue;
        items.push({title:titleText(title || alt || 'Wallpapers.com'),url,image:thumb,file:high,
          credit:credit_url,meta:'高清图片'});
      }
      return items;
    }
  };
  const aniBG = {
    name:'AniBG',kind:'image',categories:{all:'推荐',anime:'动漫',pixel:'像素',night:'夜景'},
    async list(category='all',query='',page=1) {
      const q=queryText(query);
      const args=new URLSearchParams({lang:'zh',limit:16,offset:(page-1)*16});
      if (category==='night') args.set('time','night');
      if (category==='pixel') args.set('style','pixel-art');
      if (q) args.set('q',q);
      const data=JSON.parse(await getText('https://anibg.com/api/v1/search?'+args));
      if (!Array.isArray(data.results)) throw Error('暂时无法读取场景列表。');
      const items=[];
      for (const {title,page:url,image} of data.results) {
        if (!title || !/^https:\/\/anibg\.com\/zh\/backgrounds\/[\w-]+\/[\w-]+\/$/.test(url) ||
            !/^https:\/\/anibg\.com\/i\/s\/bg-\d+\/(day|night|sunset)-1920\.jpg$/.test(image?.url) ||
            !/^https:\/\/anibg\.com\/i\/s\/bg-\d+\/(day|night|sunset)-640\.webp$/.test(image.thumbnail)) continue;
        const light={day:'白天',night:'夜晚',sunset:'黄昏'}[image.time];
        if (light) items.push({title:titleText(title),url,image:image.thumbnail,file:image.url,meta:'1920×1080 · '+light});
      }
      items.hasNext=page*16<data.total;
      return items;
    }
  };
  const shared={queryText,titleText,common,info,notAvailable};
  return [motionBGs, desktopHut, wallhaven, ...createVideoProviders(shared),
          wallpapers, aniBG, ...createImageProviders(shared)];
})();
