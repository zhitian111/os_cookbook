'use strict';
(() => {
  const $=id=>document.getElementById(id);
  const {figs,chapters,books}=coursePictures;
  const narrow=matchMedia('(max-width:820px)');
  const normalize=s=>s.normalize('NFKC').toLowerCase().replace(/\s+/g,'');
  const list=$('results'),dialog=$('viewer');
  const selectIds=['query','source','chapter','kind'];
  const prefix=f=>chapters[f.ch].split('　')[0];
  const keyOf=f=>normalize([f.name,'图'+f.fig,f.chapter,chapters[f.ch],f.title,f.cap,
    f.section,f.note,f.type,f.keywords,...(f.blocks||[]),...(f.trace?coursePictures.boot.slice(f.trace[0]-1,f.trace[1]):[]),/^\d+$/.test(f.ch)?'lab'+f.ch+' 实验'+f.ch:''].join('|'));
  const docs=new Map(figs.map(f=>[f.slug,keyOf(f)]));
  const url=name=>'images/'+name+'.png';
  const {cases,results}=coursePictures;
  const labOf=f=>f.lab||f.ch;
  const tags=new Map(figs.map(f=>[f.key.slice(4),f.slug]));
  const start=tags.get('intro-editor');
  const shortcuts=[['mini-live','文件管理'],['more-commands','常用命令'],['build-myapp-c','自制程序'],['vm-opensbi','启动记录'],['vm-boot-header','查入口地址'],['vm-uart-one','Hello,World!'],['vm-lab2-probe-all','回调与定时'],['vm-uart-one-fail','只差一项'],['vm-lab4-judge','少两条记录'],['vm-opening','运行 mGBA']];
  const sequences=[
    [['vm-lab9-judge','基础 35 项'],['mini-live','查文件与改名'],['lab9-result-up1','选做 11 项']],
    [['plain-shell','基础命令'],['more-commands','查看字节'],['ls-live','改名与列目录']],
    [['build-myapp-c','构建自己的应用'],['myapp-run','向你问好'],['myapp-notes','写便签'],['build-lamps','构建小游戏'],['lamps-game','七盏灯']],
    [['intro-editor','编辑与保存'],['intro-two-writers','读回与删除']],
    [['vm-startup-terminal','启动终端'],['vm-opensbi','平台信息'],['vm-boot-domain','交接地址'],['vm-ready','框架消息'],['vm-stop','手动停止']],
    [['vm-uart-one','首次问候'],['foundation-uart-hello','逐字回显'],['vm-short-text','换成你好'],['vm-uart-line','收一整行'],['vm-uart-poweroff','关机返回']],
    [['vm-callback','看回调'],['vm-sbi-version','查固件'],['vm-sbi-set','设闹钟'],['vm-heap-twice','借内存'],['vm-platform-addresses','读地址'],['vm-platform-version','查版本'],['vm-platform-copy','复制文件'],['vm-lab2-probe-all','全部练习'],['vm-lab2-judge','组件自检']],
    [['vm-external-symbol','查符号和装载段'],['vm-external-less-command','打开映射表'],['vm-external-less','查函数名']],
    [['vm-pool-cell','地址与借用'],['vm-pages','试用两页'],['vm-pages-menu','选择物理页组'],['vm-pages-check','评测结果']],
    [['vm-picture-command','开窗命令'],['vm-draw','看黄块'],['vm-keys','试按键']],
    [['vm-judge-graphics-command','开窗评测'],['vm-checker','棋盘'],['vm-test-rom','按键与变色'],['vm-lab12-judge','最终汇总']],
    [['vm-boot-header','文件头'],['vm-boot-load','装入位置'],['vm-entry-symbols','入口符号']],
    [['vm-judge-no-call','未调用'],['vm-judge-selected','单选一项'],['vm-uart-one-fail','一项失败'],['vm-uart-fixed-one','修好重测'],['vm-lab1-judge','整章通过']],
    [['vm-lab4-judge','实验四的 14 条'],['vm-lab4-complete','实验七后的 16 条']],
    [['vm-intro-play','移动方块'],['vm-opening','掌机模拟器']]
  ];
  function jumpLinks(parent,steps,selected){
    parent.hidden=!steps;parent.replaceChildren();
    for(const [tag,label] of steps||[]){
      const target=tags.get(tag);
      if(!target)throw new Error(tag);
      const button=document.createElement('button');
      button.textContent=label;button.dataset.go=tag;
      if(selected===target)button.setAttribute('aria-current','step');
      button.onclick=()=>{reset(target);$('title').focus({preventScroll:true})};
      parent.append(button);
    }
  }
  jumpLinks($('shortcuts'),shortcuts);
  const termsOf=row=>normalize([row[0],row[1],row[2],row[5]].join('|'));
  for(const [lab,rows] of Object.entries(cases)) {
    const text=rows.map(termsOf).join('|');
    for(const slug of results[lab].slice(2))docs.set(slug,docs.get(slug)+'|'+text);
  }
  function renderChecks(f) {
    const lab=labOf(f),rows=cases[lab],deal=$('checks');
    deal.hidden=!rows;deal.open=false;$('caseLinks').replaceChildren();
    if(!rows)return;
    const words=$('query').value.normalize('NFKC').toLowerCase().trim().split(/\s+/).filter(x=>x.length>=2);
    const match=r=>words.length>0&&words.every(w=>termsOf(r).includes(w));
    const matched=rows.filter(match);
    const [n,r,dst]=results[lab];
    const head=chapters[lab].split('　')[0];
    $('checkHeadline').textContent=matched.length?'在任务书查用例 · 匹配 '+matched.length+' 项':'在任务书查'+head+'的 '+n+' 项用例';
    const extra={
      '2':'这 11 项是组件自检，另看自己两轮回调的结果。',
      '3':'先观察三次时钟中断。实验四有页表和复制功能后，再看全部六项。',
      '4':'实验四先验页表。若只缺 vm.bad-pointer 的两条用户程序记录，做完实验七的输入等待后再回到实验四。',
      '9':'基础入口只跑 35 项。另有 11 项选做，跳过不影响基础。',
      '10':'看到 oslab> 提示符后，输入 exit，等内核结束再读最终结果。',
      '11':'用例所述的按键由评测工具发送。等到自己的 shell 启动再手工操作。',
      '12':'这是选做实验。'
    };
    $('expected').textContent=head+'的完整结果为 '+n+' 项、'+r+' 条记录。'+(extra[lab]||'')+
      (lab==='2'?'':'一个用例失败或缺记录，其他完整通过的用例照常计分。')+'点编号打开任务书。';
    for(const row of [...matched,...rows.filter(row=>!match(row))]){
      const [id,system,label,page,actual]=row,a=document.createElement('a');
      a.href='../lab-requirements.pdf#page='+actual;a.target='_blank';a.rel='noopener';
      if(match(row))a.className='match';
      a.dataset.case=system;
      for(const [tag,t] of [['code',id],['span',label],['code',system],['small','第 '+page+' 页 ↗']]){
        const el=document.createElement(tag);el.textContent=t;a.append(el);
      }
      $('caseLinks').append(a);
    }
    if(matched.length&&matched.length<=4)deal.open=true;
  }

  let active=null,items=[],shot=0;
  const buttons=new Map();
  for(const id of ['intro',...Array.from({length:13},(_,i)=>String(i)),'tools','debug','faq']){
    $('chapter').add(new Option(chapters[id],id));
  }
  for(const [id,text] of Object.entries(books)) $('source').add(new Option(text,id));
  function setList(show){
    list.hidden=narrow.matches&&!show;
    $('toggle').setAttribute('aria-expanded',String(!list.hidden));
    $('toggle').disabled=!narrow.matches;
    $('expand').textContent=list.hidden?'展开图目 ▾':'收起图目 ▴';
    if(!list.hidden && active) reveal();
  }
  function reveal(){
    const b=buttons.get(active.slug);
    if(!b||!b.parentNode||list.hidden)return;
    const r=b.getBoundingClientRect(),p=list.getBoundingClientRect();
    if(r.top<p.top||r.bottom>p.bottom)list.scrollTop+=r.top-p.top-list.clientHeight*.3;
  }
  function item(f){
    const b=document.createElement('button');
    b.className='choice'; b.dataset.id=f.slug;
    const small=document.createElement('small'),title=document.createElement('strong');
    small.textContent=prefix(f)+' · '+f.name+'图 '+f.fig+'  /  '+f.type;
    title.textContent=f.title;
    b.append(small,title);
    b.addEventListener('click',()=>{choose(f);setList(false);if(narrow.matches)$('title').focus({preventScroll:true})});
    buttons.set(f.slug,b);
    return b;
  }
  function filter(wanted,openList=false){
    const words=$('query').value.normalize('NFKC').toLowerCase().trim().split(/\s+/);
    const type=$('kind').value,book=$('source').value,ch=$('chapter').value;
    items=figs.filter(f=>(!type||f.type===type)&&(!book||f.book===book)&&(!ch||f.ch===ch)
      &&words.every(q=>docs.get(f.slug).includes(q)));
    for(const node of buttons.values()) node.removeAttribute('aria-current');
    list.replaceChildren(...items.map(f=>buttons.get(f.slug)||item(f)));
    $('status').textContent=items.length+' 幅图'+(ch?' · '+chapters[ch].split('　')[0]:'');
    $('empty').hidden=items.length>0;
    const phrase=$('query').value.trim();
    const cross='interfaces.html'+(phrase?'#query='+encodeURIComponent(phrase):'');
    $('find-function').href=cross;
    $('find-function').hidden=!phrase;
    $('functions').href=/^(?:oslab_|teaching_|\w+::)/.test(phrase)?cross:'interfaces.html';
    $('selected').hidden=!items.length;
    if(items.length)choose(items.find(f=>f.slug===wanted)||items[0]);
    else{active=null;location.replace('#');document.title='没有找到截图 · 虚拟机实拍速查'}
    setList(openList&&items.length>1);
  }
  function instruction(f){
    if(f.ch==='intro'&&f.type==='图形'||['fig:vm-faq-game-save','fig:vm-tasks-mgba'].includes(f.key))return '实验十二在桌面用 make run display=1 启动内核。在终端的 oslab> 后敲命令，再点进图形窗口按键。';
    if(f.ch==='intro'&&f.type!=='评测')return '引言先展示完成实验后能看到的结果。实验零会演示如何开机，实验十一才会用到编辑器。';
    if(f.ch==='debug'&&f.key.startsWith('fig:vm-debug-')&&f.key!=='fig:vm-debug-user-fault'||f.key.startsWith('fig:vm-step-'))return '在 Ubuntu 的两个终端中进入同一工程。终端一构建好后运行 make debug，终端二运行 make gdb。看到 (gdb) 再输入调试命令。';
    if(f.ch==='tools'&&['fig:vm-reference-clock','fig:vm-reference-stage','fig:vm-all-rust'].includes(f.key))return '这里演示的是参考工程。lab3-s 是时钟练习，lab3 还带用户态测试。自己写内核时请回到 kernel 下所选工程。';
    if(f.type==='评测' && f.ch==='12')return '用 make judge 在终端查看结果。想看画面时用 make judge display=1。两种方式都会自动截屏和按键。';
    if(f.type==='评测')return '在对应工程的 Ubuntu 终端运行 make build && make judge，按书中步骤选择范围。检查自己调用了哪些测试，等内核退出后再读最终汇总。';
    if(f.type==='图形')return '在 Ubuntu 桌面构建后，用 make run display=1 启动。命令在原终端输入，方向键交给图形窗口。';
    if(['10','11'].includes(f.ch))return '等自己的 shell 启动后再输入命令。用参考内核时，找 OSLAB_INITIAL_TASK_READY 后面的 oslab>。';
    if(f.ch==='0')return '在 Ubuntu 里按 Ctrl+Alt+T。进入 ~/oslab/kernel/c-kernel 或 ~/oslab/kernel/rust-kernel，选择一种语言。工程已配置好开机入口。';
    return '在 Ubuntu 终端按书中步骤进入相应目录。改动代码后先构建再运行。参考工程的路径和启动信息会与学生工程有所不同。';
  }
  // 只插入文本。终端中大小写、标点、空行和固件标志要与实拍一致。
  const trace=$('trace'),record=$('record');
  const rows=coursePictures.boot.map((s,i)=>{
    const span=document.createElement('span');
    span.dataset.line=i+1;span.textContent=s;
    trace.append(span);if(i+1<coursePictures.boot.length)trace.append('\n');
    return span;
  });
  const wrap=$('wrap');
  wrap.checked=narrow.matches;
  trace.classList.toggle('wrap',wrap.checked);
  wrap.addEventListener('change',()=>{
    const top=trace.scrollTop;
    const current=rows.find(el=>el.offsetTop+el.offsetHeight>top);
    trace.classList.toggle('wrap',wrap.checked);
    if(current)jumpToLine(+current.dataset.line);
  });
  function jumpToLine(n){
    const at=rows[n-1];
    if(at)trace.scrollTo({top:at.offsetTop-8,left:0});
  }
  for(const button of $('trace-tabs').querySelectorAll('button')){
    button.addEventListener('click',()=>jumpToLine(+button.dataset.row));
  }
  record.addEventListener('toggle',()=>{
    if(record.open&&active?.trace)jumpToLine(active.trace[0]);
  });
  function showTrace(f){
    record.hidden=!f.trace;
    record.open=false;
    if(!f.trace)return;
    const [a,b]=f.trace;
    $('record-range').textContent='这张图对应第 '+a+' 至 '+b+' 行。';
    rows.forEach((row,i)=>row.classList.toggle('visible-lines',i+1>=a&&i+1<=b));
  }
  function choose(f){
    if(active)buttons.get(active.slug)?.removeAttribute('aria-current');
    active=f;
    buttons.get(f.slug).setAttribute('aria-current','true');
    const index=items.indexOf(f);
    $('prev').disabled=index<=0;$('next').disabled=index===items.length-1;
    $('count').textContent=(index+1)+' / '+items.length;
    $('number').textContent=prefix(f)+' · '+f.name+'图 '+f.fig;
    $('title').textContent=f.title;
    $('section').textContent=f.section||f.chapter;
    $('page').href='../'+f.book+'.pdf#page='+f.actual;
    $('page').textContent='打开'+f.name+'第 '+f.pg+' 页 ↗';
    $('page').title='PDF 第 '+f.actual+' 页';
    $('desc').textContent=f.cap;
    const seq=sequences.find(steps=>steps.some(([tag])=>tags.get(tag)===f.slug));
    jumpLinks($('sequence'),seq,f.slug);
    document.title=f.title+' · 虚拟机实拍速查';
    const frames=$('frames');
    const tall=f.images.filter(i=>i[4]/i[3]>.48).length;
    const mode=f.images.every(i=>i[3]<=740)&&tall===2?'twocol':'';
    frames.className=mode;frames.replaceChildren();
    for(const [j,[name,x,y,w,h]] of f.images.entries()){
      const btn=document.createElement('button');
      const im=document.createElement('img');
      btn.className='plate'+((mode&&h/w<=.48)?' span':'');
      btn.style.aspectRatio=w+'/'+h;
      btn.style.maxWidth=Math.max(w*1.12,Math.min(w*1.56,550))+'px';
      btn.title='查看完整画面';
      btn.setAttribute('aria-label','放大第 '+(j+1)+' 张截图，'+f.title);
      im.alt=f.title+'，第 '+(j+1)+' 张';
      im.style.width=(128000/w)+'%';im.style.top=(-100*y/h)+'%';im.style.left=(-100*x/w)+'%';
      im.src=url(name);
      btn.append(im);btn.addEventListener('click',()=>openShot(j));frames.append(btn);
    }
    $('inputs').hidden=!f.blocks?.length&&!f.note;
    $('note').hidden=!f.note;$('note').textContent=f.note;
    $('commands').replaceChildren();
    for(const cmd of f.blocks||[]){
      const pre=document.createElement('pre'),code=document.createElement('code');
      code.textContent=cmd;pre.append(code);$('commands').append(pre);
    }
    showTrace(f);
    renderChecks(f);
    $('more').open=false;$('where').textContent=instruction(f);
    if(location.hash!=='#'+f.slug)location.replace('#'+f.slug);
    reveal();
  }
  function move(n){const f=items[items.indexOf(active)+n];if(f)choose(f)}
  function scale(full){
    $('stage').classList.toggle('full',full);
    $('scale').textContent=full?'适应窗口':'原始大小';
    $('stage').scrollTop=0;$('stage').scrollLeft=0;
  }
  function openShot(pos){
    if(pos<0||pos>=active.images.length)return;
    shot=pos;
    const [name,x,y,w,h]=active.images[shot];
    $('raw').src=url(name);$('raw').alt=active.title+'，完整画面';
    $('zoomTitle').textContent=active.name+'图 '+active.fig+' · '+active.title;
    $('save').href=url(name);$('save').download=name+'.png';
    $('imagepos').textContent=(pos+1)+' / '+active.images.length;
    $('back').disabled=pos===0;$('forward').disabled=pos===active.images.length-1;
    if(!dialog.open)dialog.showModal();
    scale(false);
  }
  function toggleScale(){
    const full=!$('stage').classList.contains('full');scale(full);
    if(full){
      const [,x,y,w,h]=active.images[shot],s=$('stage');
      s.scrollLeft=Math.max(0,Math.min(x,x+(w-s.clientWidth)/2));
      s.scrollTop=Math.max(0,Math.min(y,y+(h-s.clientHeight)/2));
    }
  }
  function reset(slug=start){
    for(const id of selectIds)$(id).value='';
    filter(slug);
  }
  for(const id of selectIds)$(id).addEventListener(id==='query'?'input':'change',()=>filter(null,true));
  $('toggle').onclick=()=>setList(list.hidden);
  $('clear').onclick=$('reset').onclick=()=>reset();
  $('prev').onclick=()=>move(-1);$('next').onclick=()=>move(1);
  $('about').onclick=()=>$('help').showModal();
  $('dismiss').onclick=()=>$('help').close();
  $('close').onclick=()=>dialog.close();
  $('scale').onclick=$('raw').onclick=toggleScale;
  $('back').onclick=()=>openShot(shot-1);$('forward').onclick=()=>openShot(shot+1);
  for(const box of [dialog,$('help')])box.addEventListener('click',e=>{
    const r=box.getBoundingClientRect();if(e.target===box&&(e.clientX<r.left||e.clientX>r.right||e.clientY<r.top||e.clientY>r.bottom))box.close();
  });
  document.addEventListener('keydown',e=>{
    if(!['ArrowLeft','ArrowRight'].includes(e.key)||e.altKey||e.ctrlKey||e.metaKey||e.shiftKey||$('help').open)return;
    if(e.target.matches('input,select,textarea'))return;
    const d=e.key==='ArrowLeft'?-1:1;
    if(dialog.open){
      if($('stage').classList.contains('full')&&e.target===$('stage'))return;
      openShot(shot+d);
    }else if(active){move(d);if(narrow.matches)setList(false)}
    e.preventDefault();
  });
  window.addEventListener('hashchange',()=>{
    const id=location.hash.slice(1);if(id!==active?.slug&&docs.has(id)){if(dialog.open)dialog.close();reset(id)}
  });
  narrow.addEventListener('change',()=>setList(false));
  const id=location.hash.slice(1);reset(docs.has(id)?id:start);
})();
