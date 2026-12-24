/*
 * Copyright (c) 2004 Scott E. Johnston
 *
 * Permission to use, copy, modify, distribute, and sell this software and
 * its documentation for any purpose is hereby granted without fee, provided
 * that the above copyright notice appear in all copies and that both that
 * copyright notice and this permission notice appear in supporting
 * documentation, and that the names of the copyright holders not be used in
 * advertising or publicity pertaining to distribution of the software
 * without specific, written prior permission.  The copyright holders make
 * no representations about the suitability of this software for any purpose.
 * It is provided "as is" without express or implied warranty.
 *
 * THE COPYRIGHT HOLDERS DISCLAIM ALL WARRANTIES WITH REGARD TO THIS
 * SOFTWARE, INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS.
 * IN NO EVENT SHALL THE COPYRIGHT HOLDERS BE LIABLE FOR ANY SPECIAL,
 * INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING
 * FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT,
 * NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION
 * WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 * 
 */

/*
 * Implementation of DrawServ class.
 */

#ifdef __llvm__
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <DrawServ/ackback-handler.h>
#include <DrawServ/draweditor.h>
#include <DrawServ/drawcomps.h>
#include <DrawServ/drawclasses.h>
#include <DrawServ/drawkit.h>
#include <DrawServ/drawlink.h>
#include <DrawServ/drawlinklist.h>
#include <DrawServ/drawserv.h>
#include <DrawServ/linkcmd.h>
#include <DrawServ/drawserv-handler.h>
#include <DrawServ/grid.h>
#include <DrawServ/gridlist.h>
#include <DrawServ/linkselection.h>
#include <DrawServ/sid.h>

#include <FrameUnidraw/framecomps.h>

#include <OverlayUnidraw/ovclasses.h>
#include <OverlayUnidraw/ovraster.h>
#include <OverlayUnidraw/ovviews.h>
#include <OverlayUnidraw/scriptview.h>

#include <Unidraw/Commands/command.h>
#include <Unidraw/Commands/edit.h>
#include <Unidraw/Commands/macro.h>
#include <Unidraw/catalog.h>
#include <Unidraw/clipboard.h>
#include <Unidraw/creator.h>
#include <Unidraw/iterator.h>
#include <Unidraw/selection.h>
#include <Unidraw/ulist.h>
#include <Unidraw/viewer.h>

#include <ComTerp/comterpserv.h>

#include <Attribute/attribute.h>
#include <Attribute/attrlist.h>
#include <Attribute/attrvalue.h>

#include <fstream.h>
#include <sstream>
#include <unistd.h>
#include <iostream>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <uuid/uuid.h>
#if !defined(__APPLE__) && !defined(IV_UUID_STRING_T_DEFINED)
#define IV_UUID_STRING_T_DEFINED
typedef char uuid_string_t[37];  /* Apple-only type; Linux libuuid lacks it */
#endif

using std::cout;
using std::cerr;

implementTable(GraphicIdTable,uint32_t,void*)
implementTable(SessionIdTable,uint32_t,void*)
implementTable(CompIdTable,void*,void*)

static int seed=0;

// utility function for grabbing key from uuid_t.
// Only needed until tables can be keyed on all 64 bits of the UUID.
// You win a lollipop if UUID8 fails you in the meantime.
extern uint32_t uuid_key(const uuid_t u)
{
    uint32_t v;
    memcpy(&v, u, sizeof(v));
    return ntohl(v);
}

/* the 8-hex-char form of uuid_key(), for wire messages and logging that
   reference an already-constructed identity -- gridtable()/sessionidtable()
   are keyed the same way, so this is enough for a peer to look the full
   uuid back up. "" for a null/absent uuid, matching an absent wire field. */
static const char* uuid_shortstr(const uuid_t u, char buf[9])
{
    if (u == NULL || uuid_is_null(u)) { buf[0] = '\0'; return buf; }
    snprintf(buf, 9, "%08X", uuid_key(u));
    return buf;
}

/*****************************************************************************/

DrawServ::DrawServ (Catalog* c, int& argc, char** argv, 
		    OptionDesc* od, PropertyData* pd) 
: OverlayUnidraw(c, argc, argv, od, pd) {
  Init();
}

DrawServ::DrawServ (Catalog* c, World* w) 
: OverlayUnidraw(c, w) {
  Init();
}

void DrawServ::Init() {
  _linklist = new DrawLinkList;

  _gridtable = new GraphicIdTable(1024);
  _sessionidtable = new SessionIdTable(256);
  _compidtable = new CompIdTable(1024);

  _freeze_active = false;
  _freeze_qid = 0;
  _freeze_generation = 0;
  _freeze_parent = nil;
  _freeze_sent_to = nil;
  _freeze_acks_pending = 0;
  _freeze_done = false;

  _paused = false;
  _flushing = false;

  create_unique_sessionid();
  char hostbuf[HOST_NAME_MAX];
  gethostname(hostbuf, HOST_NAME_MAX);
  hostbuf[HOST_NAME_MAX-1] = '\0';  // gethostname needn't NUL-terminate on truncation
  const char* username = getlogin();
  if (!username) username = "";  // getlogin() is NULL with no login session (e.g. a CI runner)
  int pid = getpid();
  int hostid = gethostid();
  SessionId* sid = new SessionId(_sessionid, pid, username, hostbuf, hostid);
  _sessionidtable->insert(uuid_key(_sessionid), sid);

  _comdraw_port = atoi(unidraw->GetCatalog()->GetAttribute("comdraw"));
}

DrawServ::~DrawServ () 
{
  Iterator it;
  _linklist->First(it);
  while(_linklist->GetDrawLink(it) && !_linklist->Done(it)) {
    DrawLink* link = _linklist->GetDrawLink(it);
    _linklist->Next(it);
    linkdown(link);
  }
  delete _linklist;
  delete _gridtable;
  delete _sessionidtable;
  delete _compidtable;
}

DrawLink* DrawServ::linkup(const char* hostname, int portnum, 
		     int state, uuid_t link_id,  ComTerp* comterp,
		     int interactive) {

  if (comterp!=NULL) comterp->handler()->alt_fd(portnum);
  
  if (state == DrawLink::new_link || state == DrawLink::one_way) {
    
    DrawLink* link = new DrawLink(hostname, portnum, state);
    link->interactive(interactive);
    if (state==DrawLink::one_way && comterp && comterp->handler()) {
      ((DrawServHandler*)comterp->handler())->drawlink(link);
      link->comhandler((DrawServHandler*)comterp->handler());
    }
    if (link_id == NULL) {
      uuid_generate(link->linkid());
    } else {
      uuid_copy(link->linkid(), link_id);
    }
    if (link->open(link->linkid())==0 && link->ok()) {
      _linklist->add_drawlink(link);
      sync_draftshare();
      return link;
    } else {
      delete link;
      return nil;
    }
  } else if (state == DrawLink::two_way) {

    // search for the link this leg answers: one we opened and are still
    // waiting on, since an already-up link is not awaiting a leg.
    Iterator i;
    _linklist->First(i);
    while(!_linklist->Done(i) &&
	  (uuid_compare(_linklist->GetDrawLink(i)->linkid(), link_id)!=0 ||
	   _linklist->GetDrawLink(i)->state() != DrawLink::new_link))
      _linklist->Next(i);

    /* if found, finalize linkup */
    if (!_linklist->Done(i)) {
      DrawLink* curlink = _linklist->GetDrawLink(i);
      curlink->linkid(link_id);
      curlink->althostname(hostname);
      curlink->state(DrawLink::two_way);
      if (comterp && comterp->handler()) {
	((DrawServHandler*)comterp->handler())->drawlink(curlink);
	curlink->comhandler((DrawServHandler*)comterp->handler());
      }
      fprintf(stderr, "link up with %s(%s) via port %d\n",
	      curlink->hostname(), curlink->althostname(), portnum);
      // fprintf(stderr, "link id %.8s\n", curlink->linkid_str());

      /* register all sessionid's with other DrawServ */
      sessionid_register(curlink);
      SendCmdString(curlink, "sid(:all)");
      char buf[BUFSIZ];
      snprintf(buf, BUFSIZ, "drawlink(:linkid \"%s\" :state 2)\n", curlink->linkid_str());
      SendCmdString(curlink, buf);

      return curlink;
    } else {
      fprintf(stderr, "confirmation of two-way link\n");
      return nil;
    }
  } else {
    fprintf(stderr, "unexpected state of %d, nothing done\n", state);
    abort();
  }
}

int DrawServ::linkdown(DrawLink* link) {
  if (link && _linklist->Includes(link)) {
    if (link->has_pending_freeze()) {
      unfreeze_fragment(link->pending_freeze_qid());
      link->clear_pending_freeze();
    }
    freeze_link_down(link);
    Resource::ref(link);  // stops _linklist->Remove from deleting it right away
    _linklist->Remove(link);
    link->close();
    remove_sids(link);
    Resource::unref(link);
    sync_draftshare();
    return 0;
  } else
    return -1;
}

DrawLink* DrawServ::linkget(const char* hostname, int portnum) {
  DrawLink* link = nil;
  if (_linklist) {
    Iterator(i);
    _linklist->First(i);
    while (!_linklist->Done(i) && !link) {
      DrawLink* l = _linklist->GetDrawLink(i);
      if (strcmp(l->hostname(),hostname)==0 && l->portnum()==portnum)
	link = l;
      _linklist->Next(i);
    }
  }
  return link;
}

DrawLink* DrawServ::linkget(uuid_t sessionid) {
  void* ptr = nil;
  sessionidtable()->find(ptr, uuid_key(sessionid));
  return ptr ? ((SessionId*)ptr)->drawlink() : nil;
}

boolean DrawServ::linksid(DrawLink* link, uuid_t& sid) {
  if (!link || !_sessionidtable) return false;
  SessionIdTable_Iterator it(*_sessionidtable);
  while (it.cur_entry() != nil) {
    SessionId* sessionid = (SessionId*)it.cur_value();
    if (sessionid && sessionid->drawlink()==link) {
      uuid_copy(sid, sessionid->sid());
      return true;
    }
    if (!it.next()) break;
  }
  return false;
}

void DrawServ::linkdump(FILE* fptr) {
  fprintf(fptr, "Host                            Alt.                            Port    LID       State\n");
  fprintf(fptr, "------------------------------  ------------------------------  ------  --------  -----\n");
  if (_linklist) {
    Iterator i;
    _linklist->First(i);
    while(!_linklist->Done(i)) {
      DrawLink* link = _linklist->GetDrawLink(i);
      fprintf(fptr, "%-30.30s  %-30.30s  %-6d  %.8s  %-3d\n", 
	      link->hostname(), link->althostname(), link->portnum(),
	      link->linkid_str(), link->state());
      _linklist->Next(i);
    }
  }
}

void DrawServ::ExecuteCmd(Command* cmd) {
  uuid_t sid;
  uuid_t grid;
  uuid_clear(sid);
  uuid_clear(grid);
  
  boolean original = false;

  /* nil is no command, as in Unidraw::ExecuteCmd() -- a graphic created
     with paste mode off logs none. */
  if (!cmd) return;

  if(!_linklist || _linklist->Number()==0)

    /* normal Unidraw command execution */
    Unidraw::ExecuteCmd(cmd);

  else {
    
    /* indirect command execution, all by script */
    std::ostringstream sbuf;
    boolean oldflag = OverlayScript::ptlist_parens();
    OverlayScript::ptlist_parens(false);
    /* arrived over a link, as opposed to a create or edit begun here */
    boolean incoming = DrawServHandler::current() && DrawServHandler::current()->drawlink();
    switch (cmd->GetClassId()) {
    case PASTE_CMD:
      {
	/* a create begun here goes to every link, even one that names an
	   id already known, such as a replayed deleted graphic's script */
	boolean send = !incoming || linklist()->Number()>1;
	boolean scripted = false;
	Clipboard* cb = cmd->GetClipboard();
	if (cb) {
	  Iterator it;
	  for (cb->First(it); !cb->Done(it); cb->Next(it)) {
	    OverlayComp* comp = (OverlayComp*)cb->GetComp(it);
	    
	    original = add_grid(comp, grid, sid);

	    std::ostringstream compbuf;
	    if (comp && (original || send) &&
		script_comp(comp, compbuf)) {
	      if (scripted) 
		sbuf << ';';
	      else 
		scripted = true;
	      sbuf << compbuf.str();
	    }
	  }
	}
	if (original || send) {
	  if (!scripted)
	    fprintf(stderr, "Failed attempt to generate script for a PASTE_CMD|OV_IMPORT_CMD\n");
	}
	/* leave out the link a create arrived on, not the one toward its
	   :sid's creator, which a replay begun elsewhere may need to reach */
	if (!incoming ||
	    !linksid(DrawServHandler::current()->drawlink(), sid))
	  uuid_copy(sid, sessionid());

	Iterator it;
	First(it);
	Editor* ed = GetEditor(it); // only 1 Editor per Unidraw
	Selection* sel = ed ? ed->GetSelection() : nil;
	if (sel) ((LinkSelection*)sel)->paste_in_progress_flag() = true;
	cmd->Execute();
	if (sel) ((LinkSelection*)sel)->paste_in_progress_flag() = false;
	break;
      }
      
      case LINK_BRUSH_CMD:
      {
	const char* script = ((LinkBrushCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	/* exclude the link back toward the change's owner so a relayed brush
	   flows onward along a chain instead of echoing to its origin. */
	uuid_copy(sid, ((LinkBrushCmd*)cmd)->dist_owner_sid());
	cmd->Execute();
	break;
      }

      case LINK_TRANSFORM_CMD:
      {
	const char* script = ((LinkTransformCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	uuid_copy(sid, ((LinkTransformCmd*)cmd)->dist_owner_sid());
	cmd->Execute();
	break;
      }

      case LINK_FONT_CMD:
      {
	const char* script = ((LinkFontCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	uuid_copy(sid, ((LinkFontCmd*)cmd)->dist_owner_sid());
	cmd->Execute();
	break;
      }

      case LINK_PATTERN_CMD:
      {
	const char* script = ((LinkPatternCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	uuid_copy(sid, ((LinkPatternCmd*)cmd)->dist_owner_sid());
	cmd->Execute();
	break;
      }

      case LINK_COLOR_CMD:
      {
	const char* script = ((LinkColorCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	uuid_copy(sid, ((LinkColorCmd*)cmd)->dist_owner_sid());
	cmd->Execute();
	break;
      }

      case LINK_FRONT_CMD:
      {
	/* Execute() populates the clipboard dist_script() reads, so it
	   runs first here, unlike the other Link*Cmd cases above. */
	cmd->Execute();
	const char* script = ((LinkFrontCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	uuid_copy(sid, ((LinkFrontCmd*)cmd)->dist_owner_sid());
	break;
      }

      case LINK_BACK_CMD:
      {
	cmd->Execute();
	const char* script = ((LinkBackCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	uuid_copy(sid, ((LinkBackCmd*)cmd)->dist_owner_sid());
	break;
      }

      case LINK_MOVE_CMD:
      {
	const char* script = ((LinkMoveCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	uuid_copy(sid, ((LinkMoveCmd*)cmd)->dist_owner_sid());
	cmd->Execute();
	break;
      }

      case LINK_SCALE_CMD:
      {
	/* the resulting transform depends on each comp's own alignment
	   point, so Execute() runs first and dist_script() reads it back --
	   see LinkScaleCmd's class comment, same ordering as front()/back(). */
	cmd->Execute();
	const char* script = ((LinkScaleCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	uuid_copy(sid, ((LinkScaleCmd*)cmd)->dist_owner_sid());
	break;
      }

      case LINK_ROTATE_CMD:
      {
	cmd->Execute();
	const char* script = ((LinkRotateCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	uuid_copy(sid, ((LinkRotateCmd*)cmd)->dist_owner_sid());
	break;
      }

      case LINK_DUP_CMD:
      {
	/* the duplicated comps don't exist until Execute() creates them,
	   so it runs first here, like LINK_FRONT_CMD/LINK_SCALE_CMD. */
	cmd->Execute();
	const char* script = ((LinkDupCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	uuid_copy(sid, ((LinkDupCmd*)cmd)->dist_owner_sid());
	break;
      }

      case LINK_DELETE_CMD:
      {
	/* Execute() itself captures ownership and unregisters each grid id,
	   so a solo (unlinked) node drops stale table entries too. */
	cmd->Execute();
	const char* script = ((LinkDeleteCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	uuid_copy(sid, ((LinkDeleteCmd*)cmd)->dist_owner_sid());
	break;
      }

      case LINK_GROUP_CMD:
      {
	/* the group and its id exist only once Execute() has run */
	cmd->Execute();
	const char* script = ((LinkGroupCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	uuid_copy(sid, ((LinkGroupCmd*)cmd)->dist_owner_sid());
	break;
      }

      case LINK_UNGROUP_CMD:
      {
	/* Execute() captures each group's ownership before it dissolves */
	cmd->Execute();
	const char* script = ((LinkUngroupCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	uuid_copy(sid, ((LinkUngroupCmd*)cmd)->dist_owner_sid());
	break;
      }

      case LINK_SETATTR_CMD:
      {
	/* the clipboard and the keyword list are both set before execution,
	   so the script generates first, like the graphic-state cases. */
	const char* script = ((LinkSetAttrCmd*)cmd)->dist_script();
	if (script && *script) sbuf << script;
	uuid_copy(sid, ((LinkSetAttrCmd*)cmd)->dist_owner_sid());
	cmd->Execute();
	break;
      }

      case DRAFTSHARE_CMD:
	/* a local UI toggle, never distributed or buffered by pause() itself */
	cmd->Execute();
	delete cmd;
	OverlayScript::ptlist_parens(oldflag);
	return;

      default:
	cmd->Execute();
	break;

    }
    
    /* a relayed command (arrived over a link) always keeps flowing, source
       still excluded, regardless of pause() -- only a local edit is held */
    boolean reversible = cmd->Reversible();
    if (original || linklist()->Number()>0) {
      if (_paused && !incoming)
	_pause_outbuf.push_back(PauseEntry{reversible ? cmd : nil, sbuf.str(), true});
      else
	DistributeCmdString(sbuf.str().c_str(), linkget(sid));
    }

    if (reversible) {
      cmd->Log();
    } else {
      delete cmd;
    }

    OverlayScript::ptlist_parens(oldflag);
  }
}

boolean DrawServ::write_full(int fd, const char* buf, size_t len) {
  size_t sent = 0;
  static const int max_wait_usec = 2000000;
  static const int slice_usec    =    5000;
  int waited = 0;

  boolean ok = true;
  while (sent < len) {
    ssize_t n = write(fd, buf+sent, len-sent);
    if (n > 0) {
      sent += n;
    } else if (n < 0 && errno == EINTR) {
      continue;
    } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      if (waited >= max_wait_usec) { ok = false; break; }
      /* pumps other links/timers instead of sleeping dead -- same
	 primitive as update() (ctrlfunc.c) and resolve_requests() below. */
      ACE_Time_Value timeout(0, slice_usec);
      ComterpHandler::reactor_singleton()->handle_events(timeout);
      waited += slice_usec;
    } else {
      ok = false;
      break;
    }
  }
  return ok;
}

void DrawServ::DistributeCmdString(const char* cmdstring, DrawLink* orglink) {

  if (cmdstring==NULL || *cmdstring=='\0') return;

  /* targets are ref'd via Append(); write_full() pumps the reactor, so
     Includes() below re-validates each one before it's touched again. */
  DrawLinkList* targets = new DrawLinkList;
  Iterator i;
  _linklist->First(i);
  while (!_linklist->Done(i)) {
    DrawLink* link = _linklist->GetDrawLink(i);
    if (link && link != orglink && link->state()==DrawLink::two_way)
      targets->Append(link);
    _linklist->Next(i);
  }

  Iterator ti;
  targets->First(ti);
  while (!targets->Done(ti)) {
    DrawLink* link = targets->GetDrawLink(ti);
    if (_linklist->Includes(link)) {
      send_line(link, cmdstring);
    }
    targets->Next(ti);
  }
  delete targets;
}

void DrawServ::SendCmdString(DrawLink* link, const char* cmdstring) {

  if (cmdstring==NULL || *cmdstring=='\0') return;

  if (link) {
    /* ref'd since write_full() pumps the reactor; Includes() below
       re-validates before start_timer() touches link again. */
    Resource::ref(link);
    send_line(link, cmdstring);
    Resource::unref(link);
  }
}

void DrawServ::pause() {
  _paused = true;
  sync_draftshare();
}

void DrawServ::unpause() {
  if (_flushing) return;
  _flushing = true;
  /* _paused stays true through the drain: write_full() pumps the reactor,
     so a local edit landing mid-drain queues behind it, not ahead of it */
  while (!_pause_outbuf.empty()) {
    /* swapped into _draining, not a local, so NotifyUndo/NotifyRedo can
       still reach an entry while this pass is sending it */
    _draining.swap(_pause_outbuf);
    for (unsigned int i = 0; i < _draining.size(); i++)
      if (_draining[i].active)
	DistributeCmdString(_draining[i].script.c_str());
    _draining.clear();
    // re-loop until a pass adds nothing new, then clear _paused
  }
  _paused = false;
  _flushing = false;
  sync_draftshare();
}

void DrawServ::sync_draftshare() {
  Iterator it;
  First(it);
  Editor* ed = GetEditor(it); // only 1 Editor per Unidraw
  /* virtual dispatch, not a cast: a Flipbook or GraphEditor window has
     no draft/share checkbox and just no-ops (Editor::SyncDraftShare) */
  if (ed) ed->SyncDraftShare(_paused);
}

/* Log() wraps a first edit's command in a MacroCmd paired with a DirtyCmd
   (unidraw.c), so Undo()/Redo() can hand back a MacroCmd containing the
   pointer a PauseEntry holds rather than that pointer itself. */
static boolean cmd_contains(Command* logged, Command* target) {
  if (logged == target) return true;
  if (logged->IsA(MACRO_CMD)) {
    MacroCmd* mc = (MacroCmd*)logged;
    Iterator i;
    for (mc->First(i); !mc->Done(i); mc->Next(i))
      if (cmd_contains(mc->GetCommand(i), target)) return true;
  }
  return false;
}

boolean DrawServ::withhold_entry(std::vector<PauseEntry>& buf, Command* cmd, boolean wantactive) {
  for (int i = (int)buf.size()-1; i >= 0; i--) {
    if (buf[i].cmd && buf[i].active==wantactive && cmd_contains(cmd, buf[i].cmd)) {
      buf[i].active = !wantactive;
      return true;
    }
  }
  return false;
}

void DrawServ::NotifyUndo(Command* cmd) {
  // the mid-drain batch is checked too, in case undo() runs from a
  // reactor pump nested inside unpause()'s own distribution
  if (!withhold_entry(_pause_outbuf, cmd, true))
    withhold_entry(_draining, cmd, true);
}

void DrawServ::NotifyRedo(Command* cmd) {
  if (!withhold_entry(_pause_outbuf, cmd, false))
    withhold_entry(_draining, cmd, false);
}

// generate request to register each locally unique session id
void DrawServ::sessionid_register(DrawLink* link) {
  SessionIdTable* table = ((DrawServ*)unidraw)->sessionidtable();
  SessionIdTable_Iterator it(*table);
  while(it.more()) {
    if(it.cur_value()) {
      SessionId* sessionid = (SessionId*)it.cur_value();
      if (sessionid && sessionid->drawlink() != link) {
	char buf[BUFSIZ];
	uuid_string_t sid_str;
	uuid_unparse(sessionid->sid(), sid_str);
	snprintf(buf, BUFSIZ, "sid(\"%s\" :pid %d :user \"%s\" :host \"%s\" :hostid 0x%08x)%c", 
		 sid_str, sessionid->pid(), sessionid->username(),
		 sessionid->hostname(), sessionid->hostid(), '\0');
	SendCmdString(link, buf);
      }
    }
    it.next();
  }
}

// handle request to register session id
void DrawServ::sessionid_register_handle
(DrawLink* link, uuid_t sid, int pid,
 const char* username, const char* hostname, int hostid)
{
  if (link == NULL) return;

  /* a sid already on record via a different link marks that link
     redundant with this one -- bench it instead of re-propagating. */
  SessionIdTable* sidtable = ((DrawServ*)unidraw)->sessionidtable();
  void* ptr = nil;
  sidtable->find(ptr, uuid_key(sid));
  SessionId* known = (SessionId*)ptr;
  if (known) {
    DrawLink* via = known->drawlink();
    if (via == link) return;   // already recorded via this same link

    DrawLink* other = via;
    if (other == nil) {
      /* our own sid echoed back is expected, not a cycle; it's redundant
	 only if link's peer is already reached some other way -- find it. */
      Iterator it;
      _linklist->First(it);
      while (!_linklist->Done(it)) {
	DrawLink* o = _linklist->GetDrawLink(it);
	if (o != link && o->same_peer(link)) { other = o; break; }
	_linklist->Next(it);
      }
      if (!other) return;
    }

    /* compare linkid's, not arrival order -- a linkid is minted once by
       its initiator and copied unchanged to the far end, so every node
       comparing this pair reaches the same answer regardless of order. */
    DrawLink* loser = uuid_compare(link->linkid(), other->linkid()) < 0 ? other : link;

    /* never bench a node's only active link: redundant traffic once is
       cheap, losing the sole path out is a real disconnection. */
    if (sole_active_link(loser)) return;

    bench(loser);
    return;
  }

  SessionId* session_id = new SessionId(sid, pid, username, hostname, hostid, link);
  sidtable->insert(uuid_key(sid), session_id);

  /* propagate */
  sessionid_register_propagate(link, sid, pid, username,
			       hostname, hostid);
}

// propagate request to register session id
void DrawServ::sessionid_register_propagate
(DrawLink* link, uuid_t sid, int pid, 
 const char* username, const char* hostname, int hostid)
{
  Iterator it;
  _linklist->First(it);

  uuid_string_t sid_str;
  uuid_unparse(sid, sid_str);
  
  while (!_linklist->Done(it)) {
    char buf[BUFSIZ];
    DrawLink* otherlink = _linklist->GetDrawLink(it);
    if (otherlink != link && otherlink->state() == DrawLink::two_way) {
      snprintf(buf, BUFSIZ, "sid(\"%s\" :pid %d :user \"%s\" :host \"%s\" :hostid 0x%08x)%c", sid_str, pid, username, hostname, hostid, '\0');
      SendCmdString(otherlink, buf);
    }
    _linklist->Next(it);
  }
}

void DrawServ::unique_grid(uuid_t uuid) {
  uuid_generate(uuid);
}

int DrawServ::test_grid(uuid_t id) {
  GraphicIdTable* table = ((DrawServ*)unidraw)->gridtable();
  void* ptr = nil;
  table->find(ptr, uuid_key(id));
  if (ptr) 
    return 0;
  else
    return 1;
}

void DrawServ::create_unique_sessionid() {
  uuid_generate(_sessionid);
  uuid_unparse(_sessionid, _sessionid_str);
}

int DrawServ::test_sessionid(uuid_t id) {
  SessionIdTable* table = ((DrawServ*)unidraw)->sessionidtable();
  void* ptr = nil;
  table->find(ptr, uuid_key(id));
  if (ptr) 
    return 0;
  else
    return 1;
}

void DrawServ::grid_message(GraphicId* grid) {
  char buf[BUFSIZ];
  char idbuf[9], selbuf[9], sidbuf[9];
  if (grid->selected()==LinkSelection::LocallySelected ||
      (uuid_compare(grid->selector(), sessionid())==0 && grid->selected()==LinkSelection::NotSelected)) {
    snprintf(buf, BUFSIZ, "grid(\"%s\" \"%s\" :state %d :class \"%s\")%c",
	     uuid_shortstr(grid->id(), idbuf), uuid_shortstr(grid->selector(), selbuf),
	     grid->selected()==LinkSelection::LocallySelected ?
	     LinkSelection::RemotelySelected : LinkSelection::NotSelected,
	     grid->compclass(), '\0');
    DistributeCmdString(buf);
  } else {

    /* find link on which current selector lives */
    DrawLink* link = _linklist->find_drawlink(grid);

    if (link) {
      /* a fresh generation each time we ask, so a delayed answer can be
	 told apart from one for a request that replaced it. */
      snprintf(buf, BUFSIZ, "grid(\"%s\" \"%s\" :request \"%s\" :gen %d :class \"%s\")%c",
	       uuid_shortstr(grid->id(), idbuf), uuid_shortstr(grid->selector(), selbuf),
	       uuid_shortstr(sessionid(), sidbuf),
	       grid->next_reqgen(), grid->compclass(), '\0');
      SendCmdString(link, buf);
    }
  }
}
  
// handle reserve request from remote DrawLink.
void DrawServ::grid_message_handle(DrawLink* link, uuid_t id, uuid_t selector,
				   int state, uuid_t newselector, int gen)
{
  void* ptr = nil;
  gridtable()->find(ptr, uuid_key(id));
  char idbuf[9], selbuf[9], newselbuf[9], sidbuf[9];

  if (ptr) {
    GraphicId* grid = (GraphicId*)ptr;

    /* if this request is aimed here */
    if (uuid_compare(selector,sessionid())==0 &&
	newselector != NULL && !uuid_is_null(newselector)) {

      /* if graphic is still locally owned */
	if (uuid_compare(grid->selector(), sessionid())==0) {

	/* if graphic is not actually selected */
	if ((grid->selected()==LinkSelection::NotSelected ||
	     grid->selected()==LinkSelection::WaitingToBeSelected)) {
	  grid->selected(LinkSelection::NotSelected);
	  grid->selector(newselector);
	  grid->grantgen(gen);
	  char buf[BUFSIZ];
	  snprintf(buf, BUFSIZ, "grid(\"%s\" \"%s\" :grant \"%s\" :gen %d :class \"%s\")%c",
		   uuid_shortstr(grid->id(), idbuf), uuid_shortstr(newselector, newselbuf),
		   uuid_shortstr(sessionid(), sidbuf),
		   gen, grid->compclass(), '\0');
	  SendCmdString(link, buf);
	  fprintf(stderr, "grid: request granted\n");
	}

	  /* else deny it, because it is selected */
	else {
	  char buf[BUFSIZ];
	  /* asker in the selector field, us as the value, the same shape a
	     grant has, so a refusal can be relayed the same way a grant is. */
	  snprintf(buf, BUFSIZ, "grid(\"%s\" \"%s\" :deny \"%s\" :gen %d :class \"%s\")%c",
		   uuid_shortstr(grid->id(), idbuf), uuid_shortstr(newselector, newselbuf),
		   uuid_shortstr(sessionid(), sidbuf),
		   gen, grid->compclass(), '\0');
	  SendCmdString(link, buf);
	  fprintf(stderr, "grid: request denied, graphic locally selected\n");
	}
      }

      /* else reformulate this request and pass it along */
      else if (linkget(grid->selector()) != link) {
	fprintf(stderr, "grid: request passed along to current selector\n");
	char buf[BUFSIZ];
	snprintf(buf, BUFSIZ, "grid(\"%s\" \"%s\" :request \"%s\" :gen %d :class \"%s\")%c",
		 uuid_shortstr(grid->id(), idbuf), uuid_shortstr(grid->selector(), selbuf),
		 uuid_shortstr(newselector, newselbuf),
		 gen, grid->compclass(), '\0');
	SendCmdString(linkget(grid->selector()), buf);
      }

      /* our record points back where the request came from, so passing it
	 on would just return it; refuse instead so the asker gets an answer. */
      else {
	fprintf(stderr, "grid: request would go back where it came from, refused\n");
	char buf[BUFSIZ];
	snprintf(buf, BUFSIZ, "grid(\"%s\" \"%s\" :deny \"%s\" :gen %d :class \"%s\")%c",
		 uuid_shortstr(grid->id(), idbuf), uuid_shortstr(newselector, newselbuf),
		 uuid_shortstr(sessionid(), sidbuf),
		 gen, grid->compclass(), '\0');
	SendCmdString(link, buf);
      }
    }

    /* else this request and/or simple state update should be passed along */
    else {
      /* if simple state, set the values here, and pass it on to everyone else */
      if (((const char *)newselector)==NULL || uuid_is_null(newselector)) {
	if (linklist()->Number()>1)
	  fprintf(stderr, "grid: state change passed along to everyone else\n");

	/* "free, still held by the node we asked" is what our request is
	   waiting on, not news that voids it; every other change does. */
	if (!(grid->selected()==LinkSelection::WaitingToBeSelected &&
	      state==LinkSelection::NotSelected &&
	      selector != NULL &&
	      uuid_compare(grid->selector(), selector)==0)) {
	  if (grid->selected()==LinkSelection::WaitingToBeSelected) {
	    /* ownership moved while we were asking; nobody refused us, but
	       resolve it the way a denial resolves, since it reads the same. */
	    LinkSelection* lsel =
	      (LinkSelection*)DrawKit::Instance()->GetEditor()->GetSelection();
	    if (lsel) lsel->request_resolved_check(false, FILELINE);
	  }
	  grid->selector(selector);
	  grid->selected(state);
	}

	/* relay what was announced, not what we hold */
	char buf[BUFSIZ];
	snprintf(buf, BUFSIZ, "grid(\"%s\" \"%s\" :state %d :class \"%s\")%c",
		 uuid_shortstr(grid->id(), idbuf), uuid_shortstr(selector, selbuf), state,
		 grid->compclass(), '\0');
	DistributeCmdString(buf, link);
      }

      /* else pass the request on to the target selector */
      else if (linkget(grid->selector()) != link) {
	fprintf(stderr, "grid:  request passed along to targeted selector\n");
	char buf[BUFSIZ];
	snprintf(buf, BUFSIZ, "grid(\"%s\" \"%s\" :request \"%s\" :gen %d :class \"%s\")%c",
	  uuid_shortstr(grid->id(), idbuf), uuid_shortstr(selector, selbuf),
	  uuid_shortstr(newselector, newselbuf),
	  gen, grid->compclass(), '\0');
	SendCmdString(linkget(grid->selector()), buf);
      }

      /* as above: back the way it came is not onward */
      else {
	fprintf(stderr, "grid:  request would go back where it came from, refused\n");
	char buf[BUFSIZ];
	snprintf(buf, BUFSIZ, "grid(\"%s\" \"%s\" :deny \"%s\" :gen %d :class \"%s\")%c",
	  uuid_shortstr(grid->id(), idbuf), uuid_shortstr(newselector, newselbuf),
	  uuid_shortstr(sessionid(), sidbuf),
	  gen, grid->compclass(), '\0');
	SendCmdString(link, buf);
      }
    }
  }
}

/* a refusal on its way back to whoever asked.  A request carries the asker and
   so does a grant, so both can be relayed; a refusal used to carry only the node
   that refused, which in a hub-and-spoke table is not where it has to go -- it
   was applied at the hub and dropped, and the spoke that asked waited for ever
   in WaitingToBeSelected. */
void DrawServ::grid_deny(DrawLink* link, uuid_t id, uuid_t requester,
			 uuid_t denier, int gen)
{
  void* ptr = nil;
  gridtable()->find(ptr, uuid_key(id));
  if (!ptr) return;
  GraphicId* grid = (GraphicId*)ptr;

  if (requester != NULL && !uuid_is_null(requester) &&
      uuid_compare(requester, sessionid())) {
    DrawLink* rlink = linkget(requester);
    if (rlink && rlink != link) {
      char idbuf[9], reqbuf[9], denbuf[9];
      char buf[BUFSIZ];
      snprintf(buf, BUFSIZ, "grid(\"%s\" \"%s\" :deny \"%s\" :gen %d :class \"%s\")%c",
	       uuid_shortstr(grid->id(), idbuf), uuid_shortstr(requester, reqbuf),
	       uuid_shortstr(denier, denbuf),
	       gen, grid->compclass(), '\0');
      SendCmdString(rlink, buf);
      fprintf(stderr, "grid: denial passed along to the node that asked\n");
    } else
      fprintf(stderr, "grid: denial undeliverable, dropped\n");
    return;
  }

  /* only while the question is still outstanding: applying a refusal
     after withdrawal or an ownership change would overwrite newer state. */
  if (grid->selected() != LinkSelection::WaitingToBeSelected) {
    fprintf(stderr, "grid: refusal for a request no longer outstanding, ignored\n");
    return;
  }

  /* and only for the asking it answers, so a delayed refusal for a
     withdrawn-then-repeated request is not applied to its successor. */
  if (gen != grid->reqgen()) {
    fprintf(stderr, "grid: refusal for asking %d, we are on %d now, ignored\n",
	    gen, grid->reqgen());
    return;
  }

  if (denier != NULL && !uuid_is_null(denier)) {
    grid->selected(LinkSelection::RemotelySelected);
    grid->selector(denier);
  }
  fprintf(stderr, "grid: request denied\n");
  LinkSelection* lsel =
    (LinkSelection*)DrawKit::Instance()->GetEditor()->GetSelection();
  if (lsel) lsel->request_resolved_check(false, FILELINE);
}

/* a grant of ours that the responder could not take.  the grant is identified,
   so a response that has been overtaken -- we have since handed the graphic to
   someone else -- is recognisable and ignored. */
void DrawServ::grid_notaken(DrawLink* link, uuid_t id, uuid_t responder,
			    uuid_t granter, int gen)
{
  void* ptr = nil;
  gridtable()->find(ptr, uuid_key(id));
  if (!ptr) return;
  GraphicId* grid = (GraphicId*)ptr;

  if (granter==NULL || uuid_is_null(granter)) return;

  /* not our grant: a grant reaches its recipient through linkget(selector),
     so the response travels back the same way, not stopping at this relay. */
  if (uuid_compare(granter, sessionid())) {
    DrawLink* glink = linkget(granter);
    if (glink && glink != link) {
      char idbuf[9], respbuf[9], granterbuf[9];
      char buf[BUFSIZ];
      snprintf(buf, BUFSIZ, "grid(\"%s\" \"%s\" :grant \"%s\" :gen %d :notaken :class \"%s\")%c",
	       uuid_shortstr(grid->id(), idbuf), uuid_shortstr(responder, respbuf),
	       uuid_shortstr(granter, granterbuf),
	       gen, grid->compclass(), '\0');
      SendCmdString(glink, buf);
      fprintf(stderr, "grid: grant-not-taken passed along to granter\n");
    } else
      fprintf(stderr, "grid: grant-not-taken undeliverable, dropped\n");
    return;
  }

  /* the same asker can be granted the same graphic twice, so naming the
     responder alone can't tell which grant a not-taken answers; match gen too. */
  if (responder != NULL && uuid_compare(grid->selector(), responder)==0 &&
      gen==grid->grantgen()) {
    grid->selector(sessionid());
    fprintf(stderr, "grid: grant not taken, ownership restored here\n");
  } else
    fprintf(stderr, "grid: grant-not-taken overtaken, ignored\n");
}

// handle callback from remote DrawLink.
void DrawServ::grid_message_callback(DrawLink* link, uuid_t id, uuid_t selector,
				     int state, uuid_t oldselector, int gen)
{
  void* ptr = nil;
  gridtable()->find(ptr, uuid_key(id));
  char idbuf[9], selbuf[9], oldselbuf[9], sidbuf[9];

  if (ptr) {
    GraphicId* grid = (GraphicId*)ptr;

    /* if request is granted, add to selection */
    if (grid->selected()==LinkSelection::WaitingToBeSelected && selector != NULL &&
	uuid_compare(selector, sessionid())==0 &&
	gen==grid->reqgen()) {
      grid->selector(selector);
      grid->selected(LinkSelection::LocallySelected);

      
      fprintf(stderr, "grid:  request granted, add to selection now\n");
      LinkSelection* sel = (LinkSelection*)DrawKit::Instance()->GetEditor()->GetSelection();
      if (sel) {
	sel->request_resolved_check(true, FILELINE); // kaching upon 
	OverlayComp* comp = (OverlayComp*)grid->grcomp();
	sel->AddComp(comp);
	grid_message(grid);
      }
    }

    /* a grant addressed to us that we could not take: say so rather than
       forwarding it back to the granter, which would just send it here again. */
    else if (selector != NULL && uuid_compare(selector, sessionid())==0) {
      fprintf(stderr, "grid:  grant for us arrived on a graphic in %s, dropped\n",
	      LinkSelection::selected_string(grid->selected()));
      /* answer the grant, not a state message, which asserts unconditionally
	 and could undo a later handoff if stale; the granter needs to know. */
      char buf[BUFSIZ];
      snprintf(buf, BUFSIZ, "grid(\"%s\" \"%s\" :grant \"%s\" :gen %d :notaken :class \"%s\")%c",
	       uuid_shortstr(grid->id(), idbuf), uuid_shortstr(sessionid(), sidbuf),
	       uuid_shortstr(oldselector, oldselbuf),
	       gen, grid->compclass(), '\0');
      SendCmdString(link, buf);
    }

    /* otherwise, pass the granting message along */
    else {
      fprintf(stderr, "grid:  pass grant request along\n");
      char buf[BUFSIZ];
      /* forward the generation, so a requester two hops away sees the real
	 value rather than zero, which would match every grant here. */
      snprintf(buf, BUFSIZ, "grid(\"%s\" \"%s\" :grant \"%s\" :gen %d :class \"%s\")%c",
	       uuid_shortstr(grid->id(), idbuf), uuid_shortstr(selector, selbuf),
	       uuid_shortstr(oldselector, oldselbuf),
	       gen, grid->compclass(), '\0');
      SendCmdString(linkget(selector), buf);
    }
  }
}

void DrawServ::print_gridtable() {
  GraphicIdTable* table = gridtable();
  GraphicIdTable_Iterator it(*table);
  printf("grid     comptype              selector  selected             unlocked\n");
  printf("-------- --------------------  --------  -------------------  --------\n");
  while(it.more()) {
    GraphicId* grid = (GraphicId*)it.cur_value();
    OverlayComp* comp = (OverlayComp*)grid->grcomp();
    const char* comptype = comp ? comp->GetClassName() : "nil";
    uuid_string_t idstr;
    uuid_unparse(grid->id(), idstr);
    printf("%.8s %-20s  %.8s  %-19s  %s\n",
 	   idstr, comptype,
 	   grid->selectorstr(), LinkSelection::selected_string(grid->selected()),
 	   grid->unlocked() ? "unlocked" : "locked");
    it.next();
  }
}

void DrawServ::print_sidtable() {
  SessionIdTable* table = sessionidtable();
  SessionIdTable_Iterator it(*table);
  printf("key       sid       linkid   pid    hostid user             host            \n");
  printf("--------- --------  -------- ------ ------ ----             ----            \n");
  while(it.more()) {
    SessionId* sid = (SessionId*)it.cur_value();
    DrawLink* link = sid->drawlink();
    
    printf("%8x %.8s  %.8s %6d %6d %-16s %-16s\n", 
	   it.cur_key(), sid->sidstr(), link ? link->linkid_str() : "00000000", 
	   sid->pid(), sid->hostid(), sid->username(), sid->hostname());
    it.next();
  }
}

void DrawServ::remove_sids(DrawLink* link) {
  SessionIdTable* table = sessionidtable();
  SessionIdTable_Iterator it(*table);
  while(it.more()) {
    SessionId* sid = (SessionId*)it.cur_value();
    void* vsid = (void*)sid;
    DrawLink* testlink = sid->drawlink();
    int altid = it.cur_key();
    it.next();
    if (testlink==link)
      if (!table->find_and_remove(vsid, altid))
	fprintf(stderr, "unable to remove SessionId's associated with DrawLink\n");
  }
}

void DrawServ::bench(DrawLink* link) {
  if (link->state() == DrawLink::redundant) return;
  link->state(DrawLink::redundant);
  char buf[BUFSIZ];
  char idbuf[9];
  /* an already-established link's own peer is naming it, so only the log
     needs an id at all here -- the receiving side identifies the link by
     the connection the message arrived on, not by parsing this field. */
  snprintf(buf, BUFSIZ, "drawlink(:linkid \"%s\" :state %d)", uuid_shortstr(link->linkid(), idbuf), (int)DrawLink::redundant);
  SendCmdString(link, buf);
  char detail[BUFSIZ];
  snprintf(detail, BUFSIZ, "%s:%d", link->hostname() ? link->hostname() : "", link->portnum());
  link->report("Benched redundant connection", detail);
}

boolean DrawServ::sole_active_link(DrawLink* link) {
  Iterator it;
  _linklist->First(it);
  while (!_linklist->Done(it)) {
    DrawLink* l = _linklist->GetDrawLink(it);
    if (l != link && l->state() == DrawLink::two_way) return false;
    _linklist->Next(it);
  }
  return true;
}

void DrawServ::freeze_clear() {
  _freeze_active = false;
  _freeze_qid = 0;
  _freeze_parent = nil;
  delete _freeze_sent_to;
  _freeze_sent_to = nil;
  _freeze_acks_pending = 0;
  _freeze_done = false;
}

void DrawServ::freeze_request_handle(DrawLink* fromlink, freezeid_t qid) {
  // a request for a different qid than the one already held here can't be
  // serviced until that hold is released -- drop it rather than queue it,
  // so its sender times out and retries once this hold clears
  if (_freeze_active) return;

  _freeze_active = true;
  _freeze_qid = qid;
  unsigned long my_generation = ++_freeze_generation;
  _freeze_parent = fromlink;
  _freeze_done = false;
  _freeze_sent_to = new DrawLinkList;

  Iterator it;
  _linklist->First(it);
  while (!_linklist->Done(it)) {
    DrawLink* l = _linklist->GetDrawLink(it);
    if (l != fromlink && l->state() == DrawLink::two_way)
      _freeze_sent_to->add_drawlink(l);
    _linklist->Next(it);
  }

  char buf[BUFSIZ];

  // no other established links to relay to: this hold is already
  // complete, so ack back (or, if self-originated, finish) right away
  _freeze_acks_pending = _freeze_sent_to->Number();
  if (_freeze_acks_pending == 0) {
    if (_freeze_parent != nil) {
      snprintf(buf, BUFSIZ, "drawlink(:frzid \"%08X\" :ack)", qid);
      SendCmdString(_freeze_parent, buf);
    } else {
      _freeze_done = true;
    }
    return;
  }

  // sends walk a private snapshot, not _freeze_sent_to itself, which can
  // be mutated out from under a live iterator while a send is in flight.
  DrawLinkList* targets = new DrawLinkList;
  Iterator si;
  _freeze_sent_to->First(si);
  while (!_freeze_sent_to->Done(si)) {
    targets->Append(_freeze_sent_to->GetDrawLink(si));
    _freeze_sent_to->Next(si);
  }

  snprintf(buf, BUFSIZ, "drawlink(:frzid \"%08X\" :req)", qid);
  Iterator ti;
  targets->First(ti);
  while (!targets->Done(ti)) {
    DrawLink* l = targets->GetDrawLink(ti);
    if (_freeze_active && _freeze_generation == my_generation &&
	_freeze_sent_to && _freeze_sent_to->Includes(l))
      SendCmdString(l, buf);
    targets->Next(ti);
  }
  delete targets;
}

void DrawServ::freeze_ack_handle(DrawLink* fromlink, freezeid_t qid) {
  if (!_freeze_active || _freeze_qid != qid) return; // stale or mismatched
  if (_freeze_acks_pending > 0) _freeze_acks_pending--;
  if (_freeze_acks_pending > 0) return;

  if (_freeze_parent != nil) {
    char buf[BUFSIZ];
    snprintf(buf, BUFSIZ, "drawlink(:frzid \"%08X\" :ack)", _freeze_qid);
    SendCmdString(_freeze_parent, buf);
  } else {
    _freeze_done = true; // originator: unblocks freeze_fragment()'s wait loop
  }
}

void DrawServ::freeze_release_handle(DrawLink* fromlink, freezeid_t qid) {
  if (!_freeze_active || _freeze_qid != qid) return; // stale or mismatched
  if (fromlink != nil && fromlink != _freeze_parent) return; // release only ever arrives from the parent direction

  unsigned long my_generation = _freeze_generation;

  if (_freeze_sent_to) {
    // same snapshot need as freeze_request_handle(): this episode itself
    // can be cleared or replaced while a send below is in flight.
    DrawLinkList* targets = new DrawLinkList;
    Iterator si;
    _freeze_sent_to->First(si);
    while (!_freeze_sent_to->Done(si)) {
      targets->Append(_freeze_sent_to->GetDrawLink(si));
      _freeze_sent_to->Next(si);
    }

    char buf[BUFSIZ];
    snprintf(buf, BUFSIZ, "drawlink(:frzid \"%08X\" :thaw)", qid);
    Iterator ti;
    targets->First(ti);
    while (!targets->Done(ti)) {
      DrawLink* l = targets->GetDrawLink(ti);
      if (_freeze_active && _freeze_generation == my_generation && _freeze_sent_to &&
	  _freeze_sent_to->Includes(l) && l->state() == DrawLink::two_way)
	SendCmdString(l, buf);
      targets->Next(ti);
    }
    delete targets;
  }

  if (_freeze_active && _freeze_generation == my_generation) freeze_clear();
}

boolean DrawServ::freeze_fragment(freezeid_t& qid_out, const uuid_t linkid) {
  // a hold already active here belongs to some other freeze -- waiting it
  // out would risk a deadlock symmetric with a peer doing the same (each
  // side blocked on the other's release, when each release depends on the
  // other side answering first). Decline on the spot instead: if this
  // node is already frozen for something else, no linkup happens this
  // round, whether or not it would have been a cycle -- the caller can
  // simply try again once whatever holds the freeze now has cleared.
  if (_freeze_active) return false;

  qid_out = uuid_key(linkid);
  freeze_request_handle(nil, qid_out);
  if (_freeze_done) return true; // no established links to flood to: trivially frozen

  static const int max_wait_usec = 5000000;  // 5 second overall timeout, matching linkup()'s handshake wait
  static const int slice_usec    =    5000;
  int elapsed = 0;

  long oldsec, oldusec;
  get_timeout(oldsec, oldusec);
  while (!_freeze_done && elapsed < max_wait_usec) {
    set_timeout(0, slice_usec);
    Run();
    elapsed += slice_usec;
  }
  set_timeout(oldsec, oldusec);

  if (!_freeze_done) {
    freeze_release_handle(nil, _freeze_qid); // release whatever partial hold accumulated, and clear it
    return false;
  }
  return true;
}

void DrawServ::unfreeze_fragment(freezeid_t qid) {
  if (_freeze_active && _freeze_qid == qid)
    freeze_release_handle(nil, qid);
}

boolean DrawServ::freeze_holds_linkid(const uuid_t linkid) {
  return _freeze_active && _freeze_qid == uuid_key(linkid);
}

void DrawServ::freeze_link_down(DrawLink* link) {
  if (!_freeze_active) return;

  if (link == _freeze_parent) {
    /* the direction the held freeze would eventually ack back to, or
       receive its release from, is gone -- treat it exactly like a
       release arriving from that direction: thaw whatever children this
       node has relayed to and drop the hold, rather than leave a stale
       pointer for a later ack or release to dereference. */
    freeze_release_handle(link, _freeze_qid);
    return;
  }

  if (_freeze_sent_to && _freeze_sent_to->Includes(link)) {
    /* a relay target this node is still waiting on died before acking --
       its loss can't block the hold forever, so count it as answered and
       drop it before a later release flood can reach it. */
    _freeze_sent_to->Remove(link);
    if (_freeze_acks_pending > 0) _freeze_acks_pending--;
    if (_freeze_acks_pending > 0) return;
    if (_freeze_parent != nil) {
      char buf[BUFSIZ];
      snprintf(buf, BUFSIZ, "drawlink(:frzid \"%08X\" :ack)", _freeze_qid);
      SendCmdString(_freeze_parent, buf);
    } else {
      _freeze_done = true;
    }
  }
}

boolean DrawServ::cycletest(uuid_t sid, const char* host, const char* user, int pid)
{
  boolean found = false;
  SessionIdTable* table = sessionidtable();
  SessionIdTable_Iterator it(*table);
  while(it.more() && !found) {
    SessionId* sessionid = (SessionId*)it.cur_value();
    uuid_t& ssid = sessionid->sid();
    if (uuid_compare(ssid, sid)==0) {
      if (strcmp(host, sessionid->hostname())==0 && 
	  strcmp(user, sessionid->username())==0 &&
	  pid==sessionid->pid())
	found = true;
    }
    it.next();
  }
  return found;
}

boolean DrawServ::selftest(const char* host, unsigned int portnum) 
{
  if (portnum==comdraw_port()) {
    if (strcmp(host, "localhost")==0 ||
	strcmp(host, "127.0.0.1")==0)
      return 1;
    else {
      char hostbuf[HOST_NAME_MAX];
      gethostname(hostbuf, HOST_NAME_MAX);
      hostbuf[HOST_NAME_MAX-1] = '\0';  // gethostname needn't NUL-terminate on truncation
      if (strcmp(host, hostbuf)==0)
	return 1;
    }
  }
  return 0;
}

boolean DrawServ::PrintAttributeList(ostream& out, AttributeList* attrlist) {
  ALIterator i;
  for (attrlist->First(i); !attrlist->Done(i); attrlist->Next(i)) {
    Attribute* attr = attrlist->GetAttr(i);
    out << " :" << attr->Name() << " ";
    out << *attr->Value();
  }
  return true;
}

void DrawServ::SendAllToBackgroundEditor(DrawLink* link, DrawEditor* fged) {

    boolean original = false;
    uuid_t grid; uuid_clear(grid);
    uuid_t sid; uuid_clear(sid);

    // fged->GetSelection()->Clear();
    
    std::ostringstream sbuf;
    boolean oldflag = OverlayScript::ptlist_parens();
    OverlayScript::ptlist_parens(false);
    boolean scripted = false;
    DrawIdrawComp* idrawcomp = (DrawIdrawComp*)(fged->GetComponent()->IsA(DRAW_IDRAW_COMP) ? fged->GetComponent() : nil);
    
    if (idrawcomp) {
	Iterator it;
	idrawcomp->First(it);
	FrameComp* bgfcomp = (FrameComp*)idrawcomp->GetComp(it);
	if (bgfcomp) {
	    for (bgfcomp->First(it); !bgfcomp->Done(it); bgfcomp->Next(it)) {
		OverlayComp* comp = (OverlayComp*)bgfcomp->GetComp(it);
		original = add_grid(comp, grid, sid);

		std::ostringstream compbuf;
		if (comp && (original || linklist()->Number()>1) &&
		    script_comp(comp, compbuf)) {
		    if (scripted) 
			sbuf << ';';
		    else 
			scripted = true;
		    sbuf << compbuf.str();
		}
	    }
	}
    }

    OverlayScript::ptlist_parens(oldflag);

    /* then send to new background connection pasted in front */
    if (original || linklist()->Number()>1) {
	sbuf << "\n";
	SendCmdString(link, sbuf.str().c_str());
    }
    
}
    
void DrawServ::SendAllToForegroundEditor(DrawLink* link, DrawEditor* bged) {
  
    boolean original = false;
    uuid_t grid; uuid_clear(grid);
    uuid_t sid; uuid_clear(sid);
    
    std::ostringstream sbuf;
    boolean oldflag = OverlayScript::ptlist_parens();
    OverlayScript::ptlist_parens(false);
    boolean scripted = false;
    DrawIdrawComp* idrawcomp = (DrawIdrawComp*)(bged->GetComponent()->IsA(DRAW_IDRAW_COMP) ? bged->GetComponent() : nil);
    
    if (idrawcomp) {
	Iterator it;
	idrawcomp->First(it);
	FrameComp* bgfcomp = (FrameComp*)idrawcomp->GetComp(it);
	if (bgfcomp) {
	    for (bgfcomp->Last(it); !bgfcomp->Done(it); bgfcomp->Prev(it)) {
		OverlayComp* comp = (OverlayComp*)bgfcomp->GetComp(it);
		original = add_grid(comp, grid, sid);
		
		std::ostringstream compbuf;
		if (comp && (original || linklist()->Number()>1) &&
		    script_comp(comp, compbuf)) {
		    if (scripted) 
			sbuf << ';';
		    else 
			scripted = true;
		    sbuf << "_comp=" << compbuf.str() << ";back(_comp)";
		}
	    }
	}
    }
    
    OverlayScript::ptlist_parens(oldflag);

    /* then send to new foreground connection pasted in front and moved to back */
    if (original || linklist()->Number()>1) {
	sbuf << "\n";
	SendCmdString(link, sbuf.str().c_str());
    }
    
}

void DrawServ::remove_grid(OverlayComp* comp) {
    void* ptr = nil;
    compidtable()->find(ptr, (void*)comp);
    if (ptr) {
        /* tombstone, not destroy -- the id survives in gridtable() under
           its same identity for undo and any in-flight message to land on. */
        GraphicId* graphicid = (GraphicId*)ptr;
        /* a tombstone holds no request: NotSelected routes a late grant to
           the :notaken answer, so ownership returns to the granter. */
        if (graphicid->selected()==LinkSelection::WaitingToBeSelected) {
            LinkSelection* sel = (LinkSelection*)DrawKit::Instance()->GetEditor()->GetSelection();
            if (sel) sel->request_withdrawn();
        }
        graphicid->selected(LinkSelection::NotSelected);
        graphicid->grcomp(nil);
        graphicid->deleted(true);
    }
    if (comp && comp->IsA(OVERLAYS_COMP)) {
        OverlaysComp* comps = (OverlaysComp*)comp;
        Iterator i;
        for (comps->First(i); !comps->Done(i); comps->Next(i))
            remove_grid((OverlayComp*)comps->GetComp(i));
    }
}

void DrawServ::restore_grid(OverlayComp* comp, uuid_t id, uuid_t selector) {
    void* ptr = nil;
    gridtable()->find(ptr, uuid_key(id));
    /* reuse the tombstoned GraphicId so the id keeps its identity. */
    GraphicId* graphicid = ptr ? (GraphicId*)ptr : new GraphicId(selector);
    if (!ptr) graphicid->set_id(id);
    graphicid->grcomp(comp);
    graphicid->selector(selector);
    graphicid->selected(LinkSelection::NotSelected);
    graphicid->deleted(false);
    add_child_grids(comp, selector);
}

boolean DrawServ::add_grid(OverlayComp* comp, uuid_t grid, uuid_t sid) {
    boolean original = add_one_grid(comp, grid, sid, nil);
    add_child_grids(comp, sid);
    return original;
}
    

void DrawServ::send_line(DrawLink* link, const char* cmdstring) {
  int fd = link->handle();
  if (fd<0) return;
  link->log_outgoing_command(cmdstring);
  char prefix[32];
  int prefixlen = link->debug_usec()>0 ?
    snprintf(prefix, sizeof(prefix), "usleep(%d);", link->debug_usec()) : 0;
  if (!write_full(fd, prefix, prefixlen) ||
      !write_full(fd, cmdstring, strlen(cmdstring)) || !write_full(fd, "\n", 1))
    fprintf(stderr, "drawserv: failed to send command to %s:%d (lid=%.8s): %s\n",
	    link->hostname(), link->portnum(), link->linkid_str(), strerror(errno));
  if (_linklist->Includes(link))
    link->ackhandler()->start_timer();
}

boolean DrawServ::add_one_grid(OverlayComp* comp, uuid_t grid, uuid_t sid,
			       unsigned char* owner) {
    boolean original = false;
    static int grid_sym = symbol_add("grid");
    static int sid_sym = symbol_add("sid");
    
    AttributeList* al = comp->GetAttributeList();
    if (al!=NULL) {
	
	AttributeValue *gridv = al->find(grid_sym);
	if (gridv!=NULL && gridv->is_string()) {
	  uuid_parse(gridv->string_ptr(), grid);
	}
	
	AttributeValue *sidv = al->find(sid_sym);
	if (sidv!=NULL && sidv->is_string()) {
	  uuid_parse(sidv->string_ptr(), sid);
	}
	
	
    }
    
    /* an id live on another comp was carried over by Copy(): this comp is
       a new graphic and needs an id of its own. */
    if (!uuid_is_null(grid)) {
	void *ptr = nil;
	if (gridtable()->find(ptr, uuid_key(grid))) {
	    GraphicId* graphicid = (GraphicId*)ptr;
	    if (!graphicid->deleted() && graphicid->grcomp() != comp) {
		uuid_clear(grid);
		uuid_clear(sid);
	    }
	}
    }

    /* unique id already assigned */
    if (!uuid_is_null(grid) && !uuid_is_null(sid)) {
	void *ptr = nil;
	if (gridtable()->find(ptr, uuid_key(grid))) {
	    GraphicId* graphicid = (GraphicId*)ptr;
	    // graphicid->selected(LinkSelection::WaitingToBeSelected);
	    /* a create carrying a deleted graphic's id revives that id. */
	    if (graphicid->deleted())
		restore_grid(comp, grid, sid);
	} else {
	    GraphicId* graphicid = new GraphicId(sid);
	    graphicid->grcomp(comp);
	    graphicid->set_id(grid);
	    graphicid->selector(sid);
	    graphicid->selected(LinkSelection::NotSelected);
	}
    } 
    
    /* generate unique id and add as attribute */
    /* also mark with selector id */
    else {
	original = true;
	/* a descendant's id is only a name: the top-level comp's owner
	   holds its lock. */
	uuid_t selector;
	if (owner) uuid_copy(selector, owner);
	else uuid_copy(selector, sessionid());
	GraphicId* graphicid = new GraphicId(selector);
	grid = graphicid->generate_id();
	graphicid->grcomp(comp);

	uuid_copy(grid, graphicid->id());
	uuid_string_t grid_str;
	uuid_unparse(grid, grid_str);
	AttributeValue* gridv = new AttributeValue(grid_str);
	al->add_attr(grid_sym, gridv);
	
	uuid_copy(sid, graphicid->selector());
	uuid_string_t sid_str;
	uuid_unparse(sid, sid_str);
	AttributeValue* sidv = new AttributeValue(sid_str);
	al->add_attr(sid_sym, sidv);

	#if 0
	Editor* ed = DrawKit::Instance()->GetEditor();
	OverlaySelection* sel = (OverlaySelection*)ed->GetViewer()->GetSelection();
	Iterator it;
	boolean is_selected = false;
	for (sel->First(it); !sel->Done(it); sel->Next(it)) {
	    OverlayView* view = (OverlayView*)sel->GetView(it);
	    if (view && view->GetOverlayComp() == comp) {
		is_selected = true;
		break;
	    }
	}
	graphicid->selected(is_selected ? 
			    (uuid_compare(graphicid->selector(),sessionid())==0 ? LinkSelection::LocallySelected : LinkSelection::WaitingToBeSelected) : 
			    LinkSelection::NotSelected);
	#endif
	/* an initial paste leaves the top-level graphic selected here */
	graphicid->selected(owner ? LinkSelection::NotSelected :
			    LinkSelection::LocallySelected);
    }
    return original;
}

void DrawServ::add_child_grids(OverlayComp* comp, uuid_t owner) {
    if (!comp || !comp->IsA(OVERLAYS_COMP)) return;
    OverlaysComp* comps = (OverlaysComp*)comp;
    Iterator i;
    for (comps->First(i); !comps->Done(i); comps->Next(i)) {
	OverlayComp* child = (OverlayComp*)comps->GetComp(i);
	uuid_t grid; uuid_clear(grid);
	uuid_t sid; uuid_clear(sid);
	add_one_grid(child, grid, sid, owner);
	add_child_grids(child, owner);
    }
}

boolean DrawServ::nested_grid(OverlayComp* comp) {
    OverlayComp* parent = comp ? (OverlayComp*)comp->GetParent() : nil;
    void* ptr = nil;
    return parent && compidtable()->find(ptr, (void*)parent);
}

boolean DrawServ::script_comp(OverlayComp* comp, ostream& out) {
    Creator* creator = unidraw->GetCatalog()->GetCreator();
    OverlayScript* scripter = (OverlayScript*)
	creator->Create(Combine(comp->GetClassId(), SCRIPT_VIEW));
    if (!scripter) return false;
    scripter->SetSubject(comp);
    /* a group's Definition() reads the child views Update() builds */
    scripter->Update();
    if (comp->IsA(OVRASTER_COMP))
	((RasterScript*)scripter)->SetCommandSerialize(true);
    /* a peer needs every child add_child_grids() named, :readonly or not */
    boolean oldflag = OverlayScript::readonly_children();
    OverlayScript::readonly_children(true);
    boolean status = scripter->Definition(out);
    OverlayScript::readonly_children(oldflag);
    delete scripter;
    return status;
}
