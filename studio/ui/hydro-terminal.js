
/* HYDRO_TERMINAL_V1 */
(() => {
"use strict";
if (window.HydroTerminal) return;

const KEY = "HYDRO_HVFS_V1";
const HIST = "HYDRO_TERMINAL_HISTORY_V1";
const VERSION = "1.0.0";
const memory = new Map();
let undoStack = [], redoStack = [];
let clipboard = null, running = false, activeSession = 0;
let sessions = [{name:"Terminal 1", output:[], history:[]}];

const fresh = () => ({
  type:"dir", name:"/", children:{
    projects:{type:"dir",name:"projects",children:{}},
    packages:{type:"dir",name:"packages",children:{}},
    cache:{type:"dir",name:"cache",children:{}},
    trash:{type:"dir",name:"trash",children:{}}
  }
});

function loadFS() {
  try { return JSON.parse(localStorage.getItem(KEY)) || fresh(); }
  catch (_) { return fresh(); }
}
let fs = loadFS();

function saveFS() {
  localStorage.setItem(KEY, JSON.stringify(fs));
  memory.set("/", fs);
}
function normalize(p) {
  const parts = String(p || "").replace(/\\/g,"/").split("/");
  const out = [];
  for (const x of parts) {
    if (!x || x === ".") continue;
    if (x === "..") {
      if (!out.length) throw Error("Access denied: outside Hydro workspace");
      out.pop();
    } else {
      if (x.includes("\0")) throw Error("Invalid path");
      out.push(x);
    }
  }
  return "/" + out.join("/");
}
function get(path) {
  const p = normalize(path);
  let node = fs;
  for (const part of p.split("/").filter(Boolean)) {
    if (!node || node.type !== "dir" || !node.children[part])
      throw Error("Path not found: " + p);
    node = node.children[part];
  }
  return node;
}
function parent(path) {
  const p = normalize(path);
  const parts = p.split("/").filter(Boolean);
  const name = parts.pop();
  if (!name) throw Error("Cannot modify workspace root");
  return [get("/" + parts.join("/")), name, p];
}
function snapshot() {
  undoStack.push(JSON.stringify(fs));
  if (undoStack.length > 50) undoStack.shift();
  redoStack = [];
}
function mutate(fn) {
  snapshot();
  fn();
  saveFS();
}
function create(path, type, content="") {
  const [p,n] = parent(path);
  if (p.children[n]) throw Error("Already exists: " + n);
  p.children[n] = type === "dir"
    ? {type:"dir",name:n,children:{}}
    : {type:"file",name:n,content:String(content)};
}
function remove(path) {
  const [p,n] = parent(path);
  if (!p.children[n]) throw Error("Not found: " + path);
  const item = p.children[n];
  const trash = get("/trash");
  const id = "deleted_" + Date.now();
  trash.children[id] = {...item,name:id,originalPath:normalize(path)};
  delete p.children[n];
}
function clone(node, name) {
  const x = JSON.parse(JSON.stringify(node));
  x.name = name;
  return x;
}
function tokens(s) {
  return s.match(/"[^"]*"|'[^']*'|[^\s]+/g)?.map(x =>
    x.length >= 2 && (x[0] === '"' || x[0] === "'")
      ? x.slice(1,-1) : x
  ) || [];
}
function displayPath(p) {
  return normalize(p);
}
function formatSize(n) {
  return n < 1024 ? n+" B" : (n/1024).toFixed(2)+" KB";
}
function walk(node, prefix="", out=[]) {
  for (const k of Object.keys(node.children || {}).sort()) {
    const x = node.children[k];
    out.push(prefix + (x.type === "dir" ? "📁 " : "📄 ") + k);
    if (x.type === "dir") walk(x,prefix+"  ",out);
  }
  return out;
}

const commands = [
"help","version","clear","project create","project open","project list",
"project close","create folder","create file","write","list","tree",
"move","copy","cut","paste","rename","delete","restore","undo","redo",
"run","stop","storage info","package list","session list","session new",
"session switch","history","system info","workflow create","workflow save",
"workflow run","workflow list","script run"
];

const descriptions = {
"help":"Show available Hydro commands",
"project create":"Create a new project",
"project open":"Open a project",
"project list":"List projects",
"create folder":"Create a directory",
"create file":"Create a file",
"write":"Write content into a file",
"list":"List directory contents",
"tree":"Display directory tree",
"move":"Move a file or folder",
"copy":"Copy a file or folder",
"cut":"Cut a file or folder",
"paste":"Paste the cut or copied item",
"rename":"Rename a file or folder",
"delete":"Move an item into Recycle Bin",
"restore":"Restore the latest deleted item",
"undo":"Undo last filesystem operation",
"redo":"Redo filesystem operation",
"run":"Run a Hydro file through an available runtime",
"stop":"Stop the current execution if supported",
"storage info":"Show workspace storage information",
"session list":"List terminal sessions",
"session new":"Create a new terminal session",
"history":"Show command history",
"system info":"Show Hydro Terminal information",
"workflow create":"Create a workflow",
"workflow save":"Save workflow commands",
"workflow run":"Run a saved workflow",
"script run":"Run a .hterm script"
};

function emit(text, type="normal") {
  const s = sessions[activeSession];
  s.output.push({text:String(text),type,time:new Date().toLocaleTimeString()});
  if (s.output.length > 1000) s.output.shift();
  renderOutput();
}
function error(e) { emit("ERROR: " + e.message,"error"); }
function currentPath() { return sessions[activeSession].cwd || "/"; }

function renderOutput() {
  const box = document.getElementById("ht-output");
  if (!box) return;
  box.innerHTML = "";
  for (const item of sessions[activeSession].output) {
    const row = document.createElement("div");
    row.className = "ht-line ht-" + item.type;
    const time = document.createElement("span");
    time.className = "ht-time";
    time.textContent = item.time + " ";
    const content = document.createElement("span");
    content.textContent = item.text;
    row.append(time,content);
    box.appendChild(row);
  }
  box.scrollTop = box.scrollHeight;
}
function prompt() {
  const el = document.getElementById("ht-prompt");
  if (el) el.textContent = "hydro:" + currentPath() + ">";
}
function renderSessions() {
  const box = document.getElementById("ht-tabs");
  if (!box) return;
  box.innerHTML = "";
  sessions.forEach((s,i) => {
    const b = document.createElement("button");
    b.textContent = s.name;
    b.className = "ht-tab" + (i===activeSession ? " active" : "");
    b.onclick = () => {
      activeSession=i; renderSessions(); renderOutput(); prompt();
    };
    box.appendChild(b);
  });
}
function runCommand(raw) {
  const input = raw.trim();
  if (!input) return;
  emit("hydro> " + input,"command");
  const s = sessions[activeSession];
  s.history.push(input);
  try { localStorage.setItem(HIST,JSON.stringify(s.history.slice(-300))); } catch(_){}
  const a = tokens(input);
  if (a[0] === "hydro") a.shift();
  const cmd = a.join(" ");
  const arg = a.slice(1);
  const path = x => normalize(x.startsWith("/") ? x : currentPath()+"/"+x);

  try {
    switch (cmd) {
      case "help":
        emit("HYDRO TERMINAL " + VERSION,"success");
        emit("Commands:");
        commands.forEach(c => emit("  hydro " + c + " — " + (descriptions[c] || "Hydro command")));
        emit("Use: hydro help <command> for command details.");
        break;
      case "version": emit("Hydro Terminal v"+VERSION,"success"); break;
      case "clear": s.output=[]; renderOutput(); break;
      case "project create": {
        if (!arg[0]) throw Error("Usage: hydro project create <name>");
        mutate(()=>create("/projects/"+arg[0],"dir"));
        emit("Project created: "+arg[0],"success"); break;
      }
      case "project open": {
        if (!arg[0]) throw Error("Usage: hydro project open <name>");
        const p="/projects/"+arg[0]; get(p);
        s.cwd=p; prompt(); emit("Project opened: "+p,"success"); break;
      }
      case "project list":
        emit(Object.keys(get("/projects").children).join("\n") || "No projects found"); break;
      case "project close": s.cwd="/"; prompt(); emit("Project closed","success"); break;
      case "create folder":
      case "create file": {
        if (!arg[0]) throw Error("Path required");
        mutate(()=>create(path(arg[0]),cmd.endsWith("folder")?"dir":"file"));
        emit("Created: "+path(arg[0]),"success"); break;
      }
      case "write": {
        if (arg.length < 2) throw Error('Usage: hydro write <file> "content"');
        const p=path(arg.shift());
        mutate(()=>{const f=get(p); if(f.type!=="file") throw Error("Not a file"); f.content=arg.join(" ");});
        emit("File saved: "+p,"success"); break;
      }
      case "list":
      case "tree": {
        const p=arg[0]?path(arg[0]):currentPath(), n=get(p);
        if(n.type!=="dir") {emit(n.name);break;}
        const lines=cmd==="tree"?walk(n):Object.keys(n.children).map(k=>(n.children[k].type==="dir"?"📁 ":"📄 ")+k);
        emit(lines.join("\n") || "(empty directory)"); break;
      }
      case "move":
      case "copy":
      case "cut": {
        if (arg.length<2) throw Error("Usage: hydro "+cmd+" <source> <destination>");
        const src=path(arg[0]), dst=path(arg[1]);
        const node=get(src);
        if(cmd==="cut") {clipboard={node:clone(node,node.name),source:src,mode:"move"};emit("Cut: "+src,"success");break;}
        mutate(()=>{
          const [p,n]=parent(dst);
          if(p.children[n]) throw Error("Destination already exists");
          p.children[n]=clone(node,n);
          if(cmd==="move") {const [sp,sn]=parent(src);delete sp.children[sn];}
        });
        emit(cmd+" completed: "+dst,"success"); break;
      }
      case "paste": {
        if(!clipboard) throw Error("Clipboard is empty");
        const dst=normalize(currentPath()+"/"+clipboard.node.name);
        mutate(()=>{
          const [p,n]=parent(dst);
          if(p.children[n]) throw Error("Destination already exists");
          p.children[n]=clone(clipboard.node,n);
          if(clipboard.mode==="move") {
            const [sp,sn]=parent(clipboard.source); delete sp.children[sn];
          }
        });
        clipboard=null; emit("Paste completed","success"); break;
      }
      case "rename": {
        if(arg.length<2) throw Error("Usage: hydro rename <path> <new-name>");
        const p=path(arg[0]), [par,old]=parent(p), name=arg[1];
        mutate(()=>{if(par.children[name])throw Error("Name already exists");par.children[name]=clone(par.children[old],name);delete par.children[old];});
        emit("Renamed to "+name,"success"); break;
      }
      case "delete": {
        if(!arg[0]) throw Error("Path required");
        if(!confirm("Move "+arg[0]+" to Hydro Recycle Bin?")) break;
        mutate(()=>remove(path(arg[0])));
        emit("Moved to Recycle Bin","success"); break;
      }
      case "restore": {
        const t=get("/trash"), keys=Object.keys(t.children);
        if(!keys.length) throw Error("Recycle Bin is empty");
        const item=t.children[keys[keys.length-1]], dest=item.originalPath;
        mutate(()=>{
          const [p,n]=parent(dest);
          if(p.children[n]) throw Error("Original location is occupied");
          p.children[n]=clone(item,n);delete t.children[item.name];
        });
        emit("Item restored: "+dest,"success"); break;
      }
      case "undo":
        if(!undoStack.length) throw Error("Nothing to undo");
        redoStack.push(JSON.stringify(fs));fs=JSON.parse(undoStack.pop());saveFS();
        emit("Undo completed","success");break;
      case "redo":
        if(!redoStack.length) throw Error("Nothing to redo");
        undoStack.push(JSON.stringify(fs));fs=JSON.parse(redoStack.pop());saveFS();
        emit("Redo completed","success");break;
      case "storage info": {
        const bytes=new Blob([JSON.stringify(fs)]).size;
        emit("Storage: Hydro Virtual Filesystem");
        emit("Workspace size: "+formatSize(bytes));
        emit("Projects: "+Object.keys(get("/projects").children).length);
        emit("Storage mode: Persistent + Memory Cache","success");break;
      }
      case "package list":
        emit(Object.keys(get("/packages").children).join("\n")||"No packages installed");break;
      case "session list":
        sessions.forEach((x,i)=>emit((i===activeSession?"* ":"  ")+i+" "+x.name));break;
      case "session new":
        sessions.push({name:"Terminal "+(sessions.length+1),output:[],history:[],cwd:currentPath()});
        activeSession=sessions.length-1;renderSessions();renderOutput();prompt();break;
      case "session switch":
        if(!arg[0]||!sessions[Number(arg[0])])throw Error("Session not found");
        activeSession=Number(arg[0]);renderSessions();renderOutput();prompt();break;
      case "history":
        emit(s.history.join("\n")||"No command history");break;
      case "system info":
        emit("Hydro Terminal "+VERSION);
        emit("Filesystem: HVFS");
        emit("Command Engine: Hydro Native");
        emit("Runtime bridge: "+(window.HydroRuntime?"Available":"Not detected"));
        emit("Platform: "+navigator.platform);break;
      case "run": {
        if(!arg[0])throw Error("Usage: hydro run <file.hydro>");
        const file=get(path(arg[0]));
        if(file.type!=="file")throw Error("Not a file");
        if(!window.HydroRuntime || typeof window.HydroRuntime.run!=="function")
          throw Error("Hydro Runtime API is not connected. Terminal cannot compile this file yet.");
        running=true;emit("Starting "+arg[0]+"...","success");
        Promise.resolve(window.HydroRuntime.run(file.content)).then(
          x=>emit(String(x??"Execution completed"),"success"),
          e=>error(e)
        ).finally(()=>{running=false;});
        break;
      }
      case "stop":
        if(window.HydroRuntime?.stop) window.HydroRuntime.stop();
        running=false;emit("Stop requested","warning");break;
      case "workflow create":
      case "workflow save":
      case "workflow run":
      case "workflow list":
      case "script run":
        emit("Workflow and .hterm engine: reserved for the next runtime module.","warning");
        emit("The HVFS and command engine are ready for integration.");break;
      default:
        if(cmd.startsWith("cd ")) {
          const p=path(arg[0]);if(get(p).type!=="dir")throw Error("Not a directory");
          s.cwd=p;prompt();break;
        }
        throw Error("Unknown command: "+cmd+". Type hydro help");
    }
  } catch(e) { error(e); }
  prompt();
}

function autocomplete(value) {
  const box=document.getElementById("ht-suggest");
  if(!box)return;
  const q=value.trim().replace(/^hydro\s+/,"");
  const matches=commands.filter(c=>c.startsWith(q)||c.includes(q)).slice(0,7);
  box.innerHTML="";
  matches.forEach(c=>{
    const b=document.createElement("button");
    b.textContent="hydro "+c;
    const d=document.createElement("small");
    d.textContent=descriptions[c]||"Hydro command";
    b.appendChild(d);
    b.onclick=()=>{
      const input=document.getElementById("ht-input");
      input.value="hydro "+c+" ";input.focus();box.innerHTML="";
    };
    box.appendChild(b);
  });
}
function copy(text) {
  if(navigator.clipboard?.writeText) navigator.clipboard.writeText(text);
  else {
    const t=document.createElement("textarea");t.value=text;
    document.body.appendChild(t);t.select();document.execCommand("copy");t.remove();
  }
}

function mount() {
  if(document.getElementById("hydro-terminal-root"))return;
  const style=document.createElement("style");
  style.textContent=`
#ht-launch{position:fixed;right:18px;bottom:76px;z-index:99990;background:#102b48;color:#8bdcff;border:1px solid #2676aa;border-radius:12px;padding:11px 16px;font-weight:800;box-shadow:0 5px 24px #0006}
#hydro-terminal-root{position:fixed;inset:3%;z-index:99999;background:#080e18;color:#dbeafe;border:1px solid #24415f;border-radius:15px;display:none;flex-direction:column;overflow:hidden;box-shadow:0 20px 80px #000b;font:13px ui-monospace,monospace}
#ht-head{display:flex;align-items:center;justify-content:space-between;padding:12px;background:#101d2d;border-bottom:1px solid #263b54}
#ht-head strong{color:#6bd5ff;letter-spacing:1px}
#ht-actions,#ht-toolbar{display:flex;gap:6px;flex-wrap:wrap}
#hydro-terminal-root button{background:#17283d;color:#d7eaff;border:1px solid #2c4966;border-radius:7px;padding:7px 10px}
#ht-tabs{display:flex;gap:5px;padding:7px;background:#0d1725;overflow:auto}
#ht-tabs .active{background:#17436b;border-color:#48b9f0}
#ht-output{flex:1;overflow:auto;padding:12px;white-space:pre-wrap;overflow-wrap:anywhere;line-height:1.55}
.ht-line{margin:2px 0}.ht-time{color:#526b86;font-size:10px}.ht-command{color:#79cfff}.ht-success{color:#62e6a1}.ht-error{color:#ff8585}.ht-warning{color:#facc70}
#ht-suggest{display:flex;flex-direction:column;max-height:150px;overflow:auto;background:#0c1828}
#ht-suggest button{text-align:left;display:flex;justify-content:space-between}
#ht-suggest small{color:#829bb4}
#ht-entry{display:flex;gap:8px;align-items:center;padding:10px;background:#101d2d;border-top:1px solid #263b54}
#ht-prompt{color:#64caff;white-space:nowrap}
#ht-input{min-width:0;flex:1;background:#07111e;color:#e6f4ff;border:1px solid #29435e;border-radius:7px;padding:11px;outline:none;font:inherit}
#ht-toolbar{padding:8px;background:#0d1725;border-top:1px solid #263b54}
@media(max-width:600px){#hydro-terminal-root{inset:1%;font-size:12px}#ht-head{padding:8px}#ht-entry{gap:4px;padding:6px}#ht-prompt{font-size:10px}}
`;
  document.head.appendChild(style);
  const root=document.createElement("div");
  root.id="hydro-terminal-root";
  root.innerHTML=`
  <div id="ht-head"><strong>⌘ HYDRO TERMINAL</strong><div id="ht-actions"><button id="ht-new">＋ Session</button><button id="ht-close">✕</button></div></div>
  <div id="ht-tabs"></div><div id="ht-output"></div><div id="ht-suggest"></div>
  <div id="ht-entry"><span id="ht-prompt">hydro:/&gt;</span><input id="ht-input" autocomplete="off" spellcheck="false" placeholder="Enter a Hydro command..."><button id="ht-run">Run ▶</button></div>
  <div id="ht-toolbar"><button id="ht-copy-code">Copy Code</button><button id="ht-copy-output">Copy Output</button><button id="ht-stop">Stop ■</button><button id="ht-clear">Clear</button></div>`;
  document.body.appendChild(root);
  const launch=document.createElement("button");
  launch.id="ht-launch";launch.textContent="⌘ TERMINAL";
  document.body.appendChild(launch);
  const input=root.querySelector("#ht-input");
  const execute=()=>{const v=input.value;input.value="";root.querySelector("#ht-suggest").innerHTML="";runCommand(v);input.focus();};
  launch.onclick=()=>{root.style.display="flex";input.focus();renderSessions();renderOutput();prompt();};
  root.querySelector("#ht-close").onclick=()=>root.style.display="none";
  root.querySelector("#ht-run").onclick=execute;
  root.querySelector("#ht-new").onclick=()=>runCommand("hydro session new");
  root.querySelector("#ht-clear").onclick=()=>runCommand("hydro clear");
  root.querySelector("#ht-stop").onclick=()=>runCommand("hydro stop");
  root.querySelector("#ht-copy-code").onclick=()=>copy(input.value);
  root.querySelector("#ht-copy-output").onclick=()=>copy(sessions[activeSession].output.map(x=>x.text).join("\n"));
  input.addEventListener("input",()=>autocomplete(input.value));
  input.addEventListener("keydown",e=>{
    if(e.key==="Enter"){e.preventDefault();execute();}
    if(e.key==="Tab"){
      e.preventDefault();
      const first=root.querySelector("#ht-suggest button");
      if(first)first.click();
    }
    if(e.key==="ArrowUp"||e.key==="ArrowDown"){
      const h=sessions[activeSession].history;
      if(!h.length)return;
      const idx=Number(input.dataset.hist||h.length);
      const next=e.key==="ArrowUp"?Math.max(0,idx-1):Math.min(h.length,idx+1);
      input.dataset.hist=next;
      input.value=h[next]||"";
      e.preventDefault();
    }
    if(e.key==="Escape")root.querySelector("#ht-suggest").innerHTML="";
  });
  renderSessions();renderOutput();prompt();
  emit("Hydro Terminal v"+VERSION+" initialized.","success");
  emit("HVFS workspace ready. Type hydro help to begin.");
}
window.HydroTerminal={version:VERSION,run:runCommand,api:{
  normalize,get,create,save:saveFS,
  list:path=>Object.keys(get(path).children||{}),
  read:path=>get(path).content,
  write:(path,content)=>{const f=get(path);if(f.type!=="file")throw Error("Not a file");snapshot();f.content=String(content);saveFS();},
  mkdir:path=>{snapshot();create(path,"dir");saveFS();},
  createFile:path=>{snapshot();create(path,"file");saveFS();}
}};
if(document.readyState==="loading")document.addEventListener("DOMContentLoaded",mount);
else mount();
})();
