// Opening the extension does not start capture. The controller requires a second click.
let pending=false;
chrome.action.onClicked.addListener(async tab=>{
  if(pending)return;
  pending=true;
  try {
    const base=chrome.runtime.getURL('connect.html');
    const controllers=await chrome.runtime.getContexts({});
    const existing=controllers.find(c=>c.documentUrl?.startsWith(base+'#')&&c.windowId>=0);
    if(existing){
      await chrome.windows.update(existing.windowId,{focused:true});
      return;
    }
    const id=tab.url?.startsWith('https://')?tab.id:0;
    await chrome.windows.create({url:base+'#'+id,type:'popup',width:438,height:732,focused:true});
  } finally {pending=false}
});
