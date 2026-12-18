'use strict';
(() => {
  const byId = key=>document.getElementById(key);
  const {cards,chapters,judges,judgeStart}=courseFunctions;
  const tests=Object.values(judges);
  const field=['query','lab','lang','role'];
  const q=byId('query'),items=byId('cards'),lab=byId('lab'),lang=byId('lang'),role=byId('role');
  const norm=s=>s.normalize('NFKC').toLowerCase().replace(/[\s_():!.\-<>]/gu,'');
  const elem=(parent,tag,cls='',text='')=>{
    const el=document.createElement(tag);
    if (cls)el.className=cls;
    if (text)el.textContent=text;
    parent.append(el);
    return el;
  };
  const link=(parent,cls,text,ref,newTab=false)=>{
    const a=elem(parent,'a',cls,text);
    a.href=ref;
    if(newTab){a.target='_blank';a.rel='noopener'}
    return a;
  };
  const pdf=(parent,text,n)=>link(parent,'',text,'../lab-manual.pdf#page='+n,true);
  for(const [k,title] of Object.entries(chapters))lab.add(new Option(title,k));
  const groupKey=r=>r.id.replace(/-(c|rust)$/,'');
  const groups=new Map();
  const sources=new Map();
  const specific=new Set(cards.flatMap(r=>[...r.names,...r.terms.split(/\s+/u)]).map(norm));
  const tokens=s=>s.trim().split(/\s+/u).map(t=>{
    const typed=t.trim().split('(')[0];
    const terms=[norm(typed||t)];
    if (!specific.has(terms[0]) && /^([a-z][a-z_0-9]*::)+[a-z][a-z_0-9]*!?$/i.test(typed))terms.push(norm(typed.split('::').at(-1)));
    return terms;
  });
  function color(pre,txt,names) {
    const rx=/([a-zA-Z_]\w*!?)/g;
    for(const [i,line]of txt.split('\n').entries()){
      if(i)pre.append('\n');
      const at=line.indexOf('//');
      const phrase=at<0?line:line.slice(0,at);
      for (const word of phrase.split(rx)){
        if(names.includes(word))elem(pre,'b','',word);else if(word)pre.append(word);
      }
      if(at>=0){
        const s=line.slice(at),el=elem(pre,'span','note');
        const m=s.match(/^(\/\/\s+)(入参|出参|读写|实参|注意|失败|前提|返回|约定|作用|示例|类型|用法)(\s+)(.+)$/u);
        if(!m){el.textContent=s;continue}
        el.append(m[1]);
        elem(el,'span','tag',m[2]);
        el.append(m[3]);
        if(['入参','出参','读写','实参'].includes(m[2])){
          const par=m[4].match(/^\S+/)[0];
          elem(el,'span','param',par);
          el.append(m[4].slice(par.length));
        }else el.append(m[4]);
      }
    }
  }
  for(const r of cards){
    const key=groupKey(r);
    if (!groups.has(key)){
      const sheet=elem(items,'section','sheet');
      const cap=elem(sheet,'div','cap'),title=elem(cap,'div');
      elem(title,'div','name',r.experiment);
      elem(title,'h2','',r.title);
      const jump=link(cap,'photo','看实拍 · '+r.photo+' →','index.html#'+r.shot);
      jump.dataset.shot=r.shot;
      groups.set(key,{sheet,grid:elem(sheet,'div','grid'),rows:[]});
    }
    const box=groups.get(key);
    const node=elem(box.grid,'article',r.role);node.id=r.id;
    const labels=elem(node,'div','labels');
    elem(labels,'strong','',r.lang);
    elem(labels,'span','',r.role==='own'?'自己实现':'工程提供');
    const a=pdf(labels,r.put?'接收和排空 · 第 '+r.page+' 页 ↗':'指导书第 '+r.page+' 页 ↗',r.num);
    a.title='PDF 第 '+r.num+' 页';
    if(r.put){
      const p=elem(node,'p','extra');
      pdf(p,'发送一个字节 · 第 '+r.put[0]+' 页 ↗',r.put[1]);
    }
    if(r.examples){
      const p=elem(node,'p','extra');
      for(const [title,slug] of r.examples){
        if(p.childNodes.length)p.append('　');
        link(p,'',title+' →','index.html#'+slug);
      }
    }
    if(r.extra)elem(node,'p','extra',r.extra);
    color(elem(node,'pre'),r.text,r.names);
    if(r.modes){
      const info=elem(node,'p','modes');
      pdf(info,'试跑名表 · 第 '+r.table[0]+' 页 ↗',r.table[1]);
      const list=elem(info,'span');
      for(const m of r.modes)elem(list,'code','',m);
    }
    const details=elem(node,'details');
    const paths=Object.entries(r.refs);
    elem(details,'summary','',r.kind==='driver'?'查看工程内的接口约定':'查看声明所在文件');
    for(const [path,numbers] of paths){
      elem(details,'code','',path+'　行 '+[...new Set(numbers)].join('、'));
    }
    node.tabIndex=-1;
    box.rows.push({r,node,params:[...node.querySelectorAll('.param')]});
    const fields=[r.title,r.lab,r.experiment,'lab'+r.lab,'实验'+r.lab,r.lang,r.text,r.terms,r.extra,...r.names,...(r.modes||[])];
    sources.set(r.id,fields.map(norm).join('|'));
  }
  const testSection=elem(items,'section','tests');
  elem(testSection,'h2','','公开测试怎么调用');
  const exp=elem(testSection,'p','','每个入口都不带参数。调用返回后，去运行记录里看结果。Rust 的声明摘自 unsafe extern "C" 块，调用时用 unsafe { lab_api::函数名() }。');
  pdf(exp,' 第 '+judgeStart[0]+' 页的完整例子 ↗',judgeStart[1]);
  elem(testSection,'p','name','声明位置见 kernel/c-kernel/include/oslab/judge.h 和 kernel/rust-kernel/lib/lab_api.rs。');
  const bins=new Map();
  for(const r of tests){
    if(!bins.has(r.n)){
      const part=elem(testSection,'section');
      const title=elem(part,'h3');
      pdf(title,r.lab+' · 完成检查 ↗',r.num);
      bins.set(r.n,{part,entries:[]});
    }
    const b=bins.get(r.n);
    const line=elem(b.part,'div','sig');line.dataset.name=r.name;
    const c=elem(line,'pre'),rust=elem(line,'pre');
    color(c,r.c,[r.name]);color(rust,r.rust,[r.name]);
    b.entries.push({line,r,c,rust});
  }
  function listParams(matches){
    const panel=byId('args'),grid=byId('values');
    grid.replaceChildren();
    panel.hidden=!matches.length;
    if(panel.hidden)return;
    byId('arg-title').textContent=matches[0].arg[2]+' 用在哪里';
    for(const {r,node,arg}of matches){
      const [name,pos,,direction,meaning]=arg;
      const row=elem(grid,'div','match');
      const go=elem(row,'button');
      go.type='button';
      elem(go,'span','lang',r.lang);
      const tag=elem(go,'code');
      name.split('_').forEach((word,i)=>{if(i)tag.append('_',document.createElement('wbr'));tag.append(word)});
      go.title=r.title+'，查看完整声明';
      go.addEventListener('click',()=>{node.focus({preventScroll:true});node.scrollIntoView({block:'start'})});
      elem(row,'span','direction',direction);
      elem(row,'p','',meaning);
    }
  }
  function update(save=true){
    const term=q.value.trim(),words=tokens(term);
    const judgeSearch=role.value==='test'||(norm(term).startsWith('oslabjudge')&&!role.value);
    let n=0,shown=0,num=0;
    const matches=[],exact=term==='...'?term:norm(term);
    for (const {sheet,rows}of groups.values()){
      let wanted=0;
      for(const {r,node,params}of rows){
        const hit=!judgeSearch&&(!lang.value||lang.value===r.lang)&&(!lab.value||lab.value===r.lab)
          &&(term!=='...'||r.args.some(v=>v[2]===term))
          &&(!role.value||role.value===r.role)&&words.every(alts=>alts.some(t=>sources.get(r.id).includes(t)));
        node.hidden=!hit;
        if(hit){
          n++;wanted++;
          const isMatch=s=>Boolean(exact)&&((exact==='...'&&s===exact)||norm(s)===exact);
          for(const span of params)span.classList.toggle('selected',isMatch(span.textContent));
          for (const arg of r.args)if(isMatch(arg[2]))matches.push({r,node,arg});
        }
      }
      sheet.hidden=!wanted;
      if(wanted)shown++;
    }
    listParams(matches);
    testSection.hidden=!judgeSearch;
    for (const {part,entries} of bins.values()){
      let count=0;
      for(const {line,r,c,rust}of entries){
        const ok=judgeSearch&&(!lab.value||lab.value===r.n)&&words.every(alts=>alts.some(t=>norm([r.name,r.lab,'lab'+r.n,'实验'+r.n].join('|')).includes(t)));
        line.hidden=!ok;
        c.hidden=lang.value==='Rust';rust.hidden=lang.value==='C';
        if (ok)count++;
      }
      part.hidden=!count;
      num+=count;
    }
    testSection.hidden=!num;
    byId('none').hidden=Boolean(n+num);
    byId('status').textContent=judgeSearch?'找到 '+num+' 个测试入口':shown+' 个主题　'+n+' 组声明或用法';
    if(matches.length)byId('status').textContent+='　'+matches.length+' 处同名参数';
    for(const b of byId('quick').children)b.setAttribute('aria-pressed',String(b.dataset.q===term||b.dataset.role===role.value));
    if(save){
      const state=new URLSearchParams();
      for(const k of field)if(byId(k).value)state.set(k,byId(k).value);
      const token=state.toString();
      const target=location.href.split('#')[0]+(token?'#'+token:'');
      if(location.href!==target)history.replaceState(null,'',target);
    }
  }
  function load(){
    const state=new URLSearchParams(location.hash.slice(1));
    for(const k of field){
      const v=state.get(k)||'';
      const control=byId(k);
      control.value=k==='query'||Array.from(control.options).some(x=>x.value===v)?v:'';
    }
    update(false);
  }
  function reset(){for(const k of field)byId(k).value=''}
  byId('quick').addEventListener('click',e=>{
    const btn=e.target.closest('button');
    if(!btn)return;
    reset();q.value=btn.dataset.q||'';role.value=btn.dataset.role||'';update();
  });
  for (const k of field)byId(k).addEventListener(k==='query'?'input':'change',()=>update());
  byId('form').addEventListener('submit',e=>{e.preventDefault();update()});
  byId('form').addEventListener('reset',e=>{e.preventDefault();reset();update();q.focus()});
  byId('clear').onclick=()=>byId('reset').click();
  byId('top').onclick=()=>{window.scrollTo(0,0);q.focus()};
  window.addEventListener('scroll',()=>{byId('top').hidden=scrollY<350},{passive:true});
  window.addEventListener('hashchange',load);
  load();
})();
