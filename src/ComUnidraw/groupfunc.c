/*
 * Copyright (c) 2000 IET Inc.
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

#include <ComUnidraw/groupfunc.h>
#include <Attribute/attrlist.h>
#include <OverlayUnidraw/ovcmds.h>
#include <OverlayUnidraw/ovcomps.h>
#include <OverlayUnidraw/oved.h>
#include <OverlayUnidraw/ovviews.h>
#include <OverlayUnidraw/ovviewer.h>
#include <Unidraw/Commands/macro.h>
#include <Unidraw/Commands/struct.h>
#include <Unidraw/Components/grview.h>
#include <Unidraw/clipboard.h>
#include <Unidraw/iterator.h>
#include <Unidraw/selection.h>
#include <iostream.h>

using std::cerr;

/*****************************************************************************/

GrowGroupFunc::GrowGroupFunc(ComTerp* comterp, Editor* ed) : UnidrawFunc(comterp, ed) {
}

void GrowGroupFunc::execute() {
    ComValue groupval(stack_arg(0));
    ComValue grval(stack_arg(1));

    reset_stack();
    if (!groupval.object_compview() && !grval.object_compview()) return;

    OverlayViewer* viewer = (OverlayViewer*)GetEditor()->GetViewer();

    ComponentView* groupview = (ComponentView*)groupval.obj_val();
    OverlayComp* groupcomp = live_subject(groupview);

    ComponentView* grview = (ComponentView*)grval.obj_val();
    OverlayComp* grcomp = live_subject(grview);

    if (groupcomp && grcomp) {

      Iterator i;
#if 0
      /* first determine if group has non-zero members */
      groupcomp->First(i);
      if (groupcomp->Done(i)) {
	push_stack(ComValue::nullval());
	return;
      }
#endif

      MacroCmd* mcmd = new MacroCmd(GetEditor());

      /* ungroup */
      Clipboard* ucb = new Clipboard();
      ucb->Append(groupcomp);
      UngroupCmd* ucmd = new UngroupCmd(GetEditor());
      ucmd->SetClipboard(ucb);
      mcmd->Append(ucmd);

      /* regroup */
      Clipboard* gcb = new Clipboard();
      for(groupcomp->First(i); !groupcomp->Done(i); groupcomp->Next(i))
	gcb->Append(groupcomp->GetComp(i));
      gcb->Append(grcomp);
      OvGroupCmd* gcmd = new OvGroupCmd(GetEditor());
      OverlaysComp* grgroup = new OverlaysComp();
      grgroup->SetAttributeList(groupcomp->attrlist());
      gcmd->SetGroup(grgroup);
      gcmd->SetClipboard(gcb);
      mcmd->Append(gcmd);

      execute_log(mcmd);
      ComValue retval(new OverlayViewRef(grgroup), OverlaysComp::class_symid());
      push_stack(retval);
      return;
    }

    push_stack(ComValue::nullval());
}

/*****************************************************************************/

TrimGroupFunc::TrimGroupFunc(ComTerp* comterp, Editor* ed) : UnidrawFunc(comterp, ed) {
}

void TrimGroupFunc::execute() {
    ComValue groupval(stack_arg(0));
    ComValue grval(stack_arg(1));

    reset_stack();
    if (!groupval.object_compview() && !grval.object_compview()) return;

    OverlayViewer* viewer = (OverlayViewer*)GetEditor()->GetViewer();

    ComponentView* groupview = (ComponentView*)groupval.obj_val();
    OverlayComp* groupcomp = live_subject(groupview);

    ComponentView* grview = (ComponentView*)grval.obj_val();
    OverlayComp* grcomp = live_subject(grview);

    if (groupcomp && grcomp) {

      /* first determine if individual graphic really is in the group graphic */
      Iterator i;
      groupcomp->First(i);
      boolean found = false;
      while (!groupcomp->Done(i) && !found) {
	GraphicComp* subcomp = groupcomp->GetComp(i);
	if (subcomp==grcomp) found = true;
	groupcomp->Next(i);
      }
      if (!found) {
	push_stack(ComValue::nullval());
	return;
      }

      MacroCmd* mcmd = new MacroCmd(GetEditor());

      /* ungroup */
      Clipboard* ucb = new Clipboard();
      ucb->Append(groupcomp);
      UngroupCmd* ucmd = new UngroupCmd(GetEditor());
      ucmd->SetClipboard(ucb);
      mcmd->Append(ucmd);

      /* regroup */
      Clipboard* gcb = new Clipboard();
      for(groupcomp->First(i); !groupcomp->Done(i); groupcomp->Next(i))
	if (groupcomp->GetComp(i) != grcomp) 
	  gcb->Append(groupcomp->GetComp(i));
      OvGroupCmd* gcmd = new OvGroupCmd(GetEditor());
      OverlaysComp* grgroup = new OverlaysComp();
      grgroup->SetAttributeList(groupcomp->attrlist());
      gcmd->SetGroup(grgroup);
      gcmd->SetClipboard(gcb);
      mcmd->Append(gcmd);

      execute_log(mcmd);
      ComValue retval(new OverlayViewRef(grgroup), OverlaysComp::class_symid());
      push_stack(retval);
      return;
    }

    push_stack(ComValue::nullval());
}

/*****************************************************************************/

GroupFunc::GroupFunc(ComTerp* comterp, Editor* ed) : UnidrawFunc(comterp, ed) {
}

void GroupFunc::execute() {
    AttributeList* al = stack_keys();
    Resource::ref(al);
    reset_stack();

    OverlayViewer* viewer = (OverlayViewer*)GetEditor()->GetViewer();

    /* gather the current selection to group -- growgroup's "regroup" half,
       sourced from selection so a group can be bootstrapped, not just grown. */
    Selection* sel = viewer->GetSelection();
    /* members go in canvas order, as the Structure menu's Group puts them,
       so the group draws the same whichever order they were selected in */
    if (sel->Number() > 1) {
        Iterator si;
        sel->First(si);
        GraphicView* parent = (GraphicView*)sel->GetView(si)->GetParent();
        if (parent) sel->Sort(parent);
    }
    Clipboard* cb = new Clipboard();
    cb->Init(sel);

    /* nothing selected -> nothing to group */
    Iterator i;
    cb->First(i);
    if (cb->Done(i)) {
	delete cb;
	Unref(al);
	push_stack(ComValue::nullval());
	return;
    }

    OverlayKit* kit = ((OverlayEditor*)GetEditor())->overlay_kit();
    OvGroupCmd* gcmd = kit->make_group_cmd(GetEditor());
    OverlaysComp* grgroup = gcmd->MakeOverlaysComp();
    /* the group holds its attributes before the command runs, so a
       distributed group can carry its id in them */
    grgroup->SetAttributeList(al);
    Unref(al);
    gcmd->SetGroup(grgroup);
    gcmd->SetClipboard(cb);
    execute_log(gcmd);

    ComValue retval(new OverlayViewRef(grgroup), OverlaysComp::class_symid());
    push_stack(retval);
}

/*****************************************************************************/

UngroupFunc::UngroupFunc(ComTerp* comterp, Editor* ed) : UnidrawFunc(comterp, ed) {
}

void UngroupFunc::execute() {
    ComValue grval(stack_arg(0));
    reset_stack();

    OverlayViewer* viewer = (OverlayViewer*)GetEditor()->GetViewer();

    /* ungroup the given group compview, else the current selection */
    Clipboard* cb = new Clipboard();
    if (grval.object_compview()) {
	ComponentView* grview = (ComponentView*)grval.obj_val();
	OverlayComp* grcomp = live_subject(grview);
	if (grcomp) cb->Append(grcomp);
    } else
	cb->Init(viewer->GetSelection());

    Iterator i;
    cb->First(i);
    if (cb->Done(i)) {
	delete cb;
	push_stack(ComValue::nullval());
	return;
    }

    OverlayKit* kit = ((OverlayEditor*)GetEditor())->overlay_kit();
    UngroupCmd* ucmd = kit->make_ungroup_cmd(GetEditor());
    ucmd->SetClipboard(cb);
    execute_log(ucmd);

    push_stack(ComValue::oneval());
}


/*****************************************************************************/

BackSelectionFunc::BackSelectionFunc(ComTerp* comterp, Editor* ed) : UnidrawFunc(comterp, ed) {
}

void BackSelectionFunc::execute() {
    ComValue grval(stack_arg(0));
    reset_stack();

    OverlayViewer* viewer = (OverlayViewer*)GetEditor()->GetViewer();

    // an explicit argument must be a component view, the same gate
    // GrowGroupFunc/TrimGroupFunc apply above, before it's safe to cast
    // obj_val() and hand the result to a Clipboard.
    if (grval.is_known() && !grval.object_compview()) {
	cerr << "WARNING: back()'s argument is not a graphic -- line "
	     << funcstate()->linenum() << "\n";
	push_stack(ComValue::nullval());
	return;
    }
    ComponentView* grview = grval.is_known() ? (ComponentView*)grval.obj_val() : nil;
    OverlayComp* grcomp = live_subject(grview);
    // a view can outlive the comp it represented, and delete() leaves a
    // tombstoned comp alive (for undo) but detached; either way it's
    // treated as gone rather than handed to the Clipboard.
    if (grview && !grcomp) {
	cerr << "WARNING: back()'s argument's subject is already gone"
		" (stale or deleted graphic reference) -- line "
	     << funcstate()->linenum() << "\n";
	push_stack(ComValue::nullval());
	return;
    }

    Clipboard* cb = new Clipboard();
    if (grval.is_known())
	cb->Append(grcomp);
    else
	cb->Init(viewer->GetSelection());
    OverlayKit* kit = ((OverlayEditor*)GetEditor())->overlay_kit();
    BackCmd* cmd = kit->make_back_cmd(GetEditor());
    cmd->SetClipboard(cb);
    
    execute_log(cmd);
    push_stack(ComValue::oneval());
    return;
}

/*****************************************************************************/

FrontSelectionFunc::FrontSelectionFunc(ComTerp* comterp, Editor* ed) : UnidrawFunc(comterp, ed) {
}

void FrontSelectionFunc::execute() {
    ComValue grval(stack_arg(0));
    reset_stack();

    OverlayViewer* viewer = (OverlayViewer*)GetEditor()->GetViewer();

    // an explicit argument must be a component view, the same gate
    // GrowGroupFunc/TrimGroupFunc apply above, before it's safe to cast
    // obj_val() and hand the result to a Clipboard.
    if (grval.is_known() && !grval.object_compview()) {
	cerr << "WARNING: front()'s argument is not a graphic -- line "
	     << funcstate()->linenum() << "\n";
	push_stack(ComValue::nullval());
	return;
    }
    ComponentView* grview = grval.is_known() ? (ComponentView*)grval.obj_val() : nil;
    OverlayComp* grcomp = live_subject(grview);
    // a view can outlive the comp it represented, and delete() leaves a
    // tombstoned comp alive (for undo) but detached; either way it's
    // treated as gone rather than handed to the Clipboard.
    if (grview && !grcomp) {
	cerr << "WARNING: front()'s argument's subject is already gone"
		" (stale or deleted graphic reference) -- line "
	     << funcstate()->linenum() << "\n";
	push_stack(ComValue::nullval());
	return;
    }

    Clipboard* cb = new Clipboard();
    if (grval.is_known())
	cb->Append(grcomp);
    else
	cb->Init(viewer->GetSelection());
    OverlayKit* kit = ((OverlayEditor*)GetEditor())->overlay_kit();
    FrontCmd* cmd = kit->make_front_cmd(GetEditor());
    cmd->SetClipboard(cb);
    
    execute_log(cmd);
    push_stack(ComValue::oneval());
    return;
}

/*****************************************************************************/

DupSelectionFunc::DupSelectionFunc(ComTerp* comterp, Editor* ed) : UnidrawFunc(comterp, ed) {
}

void DupSelectionFunc::execute() {
    reset_stack();

    // dup() always acts on the live selection, like the Duplicate menu
    // item -- select() first to duplicate a specific graphic by id.
    OverlayKit* kit = ((OverlayEditor*)GetEditor())->overlay_kit();
    DupCmd* cmd = kit->make_dup_cmd(GetEditor());
    execute_log(cmd);
    push_stack(ComValue::oneval());
    return;
}



