// jhcSocial.cpp : interface to ELI people tracking kernel for ALIA system
//
// Written by Jonathan H. Connell, jconnell@alum.mit.edu
//
///////////////////////////////////////////////////////////////////////////
//
// Copyright 2019-2020 IBM Corporation
// Copyright 2020-2026 Etaoin Systems
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//    http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
// 
///////////////////////////////////////////////////////////////////////////

#include <math.h>
#include <string.h>

#include "Reasoning/jhcActionTree.h"   // common audio
#include "Semantic/jhcNetNode.h"

#include "Interface/jms_x.h"           // common video
#include "Interface/jprintf.h"

#include "Grounding/jhcSocial.h"


///////////////////////////////////////////////////////////////////////////
//                      Creation and Initialization                      //
///////////////////////////////////////////////////////////////////////////

//= Default destructor does necessary cleanup.

jhcSocial::~jhcSocial ()
{
  delete [] cpos;
}


//= Default constructor initializes certain values.

jhcSocial::jhcSocial ()
{
  int i, n = MaxInst();

  // pool identification
  strcpy_s(tag, "Social");

  // create instance control variables
  cpos = new jhcMatrix [n];
  for (i = 0; i < n; i++)
    cpos[i].SetSize(4);    

  // body and connection 
  rwi = NULL;
  rpt = NULL;

  // processing parameters
  Defaults();
  gok = 20;                  // 0 = no ghost, else cycles to wait (80Hz)
  dbg = 2;
}


///////////////////////////////////////////////////////////////////////////
//                         Processing Parameters                         //
///////////////////////////////////////////////////////////////////////////

//= Parameters used for detecting and selecting people.

int jhcSocial::attn_params (const char *fname)
{
  jhcParam *ps = &aps;
  int ok;

  ps->SetTag("soc_attn", 0);
  ps->NextSpecF( &pnear,  26.0, "Person near alert (in)");
  ps->NextSpecF( &alone,   2.0, "Person alert reset (sec)");
  ps->NextSpecF( &scare,  18.0, "Person very near (in)");
  ps->NextSpecF( &ptol,   25.0, "Gaze pan adequate (deg)");
  ps->NextSpecF( &ttol,   15.0, "Gaze tilt adequate (deg)");
  ps->NextSpecF( &btol,    5.0, "Body orient achieved (deg)");

  ps->NextSpecF( &lquit,   2.0, "Camera orient timeout (sec)");
  ps->NextSpecF( &bquit,   5.0, "Body orient timeout (sec)");
  ok = ps->LoadDefs(fname);
  ps->RevertAll();
  return ok;
}


//= Parameters for orienting on talking heads.

int jhcSocial::snd_params (const char *fname)
{
  jhcParam *ps = &sps;
  int ok;

  ps->SetTag("soc_snd", 0);
  ps->NextSpec4( &recent, 60,   "Max speech lag (cyc)");
  ps->NextSpecF( &pdist,  36.0, "Close person offset (in)");
  ps->NextSpecF( &rsp,     0.5, "Rise rate for tall");
  ps->NextSpecF( &sdev,   15.0, "Face sound offset (deg)");
  ps->NextSpecF( &aimed,   5.0, "Gaze final offset (deg)");     // was 2
  ps->NextSpecF( &gsp,     0.5, "Gaze rate for sound"); 

  ps->NextSpecF( &side,   30.0, "Body rotate thresh (deg)");    // 0 = don't 
  ps->NextSpecF( &bsp,     1.0, "Body rotate rate");      
  ok = ps->LoadDefs(fname);
  ps->RevertAll();
  return ok;
}


//= Parameters for motion relative to people.

int jhcSocial::move_params (const char *fname)
{
  jhcParam *ps = &mps;
  int ok;

  ps->SetTag("soc_move", 0);
  ps->NextSpecF( &cozy,   28.0, "Approach front gap (in)");
  ps->NextSpecF( &direct, 20.0, "Approach until within (deg)");
  ps->NextSpecF( &aquit,  30.0, "Timeout for approach (sec)");
  ps->NextSpecF( &ideal,  28.0, "Following distance (in)");
  ps->NextSpecF( &worry,  48.0, "Too far distance (in)");
  ps->Skip();

  ps->NextSpecF( &atime,   2.0, "Approach response (sec)");
  ps->NextSpecF( &ftime,   1.0, "Follow response (sec)");
  ok = ps->LoadDefs(fname);
  ps->RevertAll();
  return ok;
}


//= Parameters for exploratory motion.

int jhcSocial::exp_params (const char *fname)
{
  jhcParam *ps = &eps;
  int ok;

  ps->SetTag("soc_exp", 0);
  ps->NextSpecF( &xsp,    0.5, "Wander motion rate");    
  ps->NextSpecF( &wtime, 60.0, "Wander timeout (sec)");
  ps->NextSpecF( &open,   0.4, "Camera stable at end (sec)");
  ps->NextSpecF( &wang,  40.0, "Final wander tilt (deg)");
  ok = ps->LoadDefs(fname);
  ps->RevertAll();
  return ok;
}


///////////////////////////////////////////////////////////////////////////
//                           Parameter Bundles                           //
///////////////////////////////////////////////////////////////////////////

//= Read all relevant defaults variable values from a file.

int jhcSocial::Defaults (const char *fname)
{
  int ok = 1;

  ok &= attn_params(fname);
  ok &= snd_params(fname);
  ok &= move_params(fname);
  ok &= exp_params(fname);
  return ok;
}


//= Write current processing variable values to a file.

int jhcSocial::SaveVals (const char *fname) const
{
  int ok = 1;

  ok &= aps.SaveVals(fname);
  ok &= sps.SaveVals(fname);
  ok &= mps.SaveVals(fname);
  ok &= eps.SaveVals(fname);
  return ok;
}


///////////////////////////////////////////////////////////////////////////
//                          Overridden Functions                         //
///////////////////////////////////////////////////////////////////////////

//= Attach physical enhanced body and make pointers to some pieces.
// NOTE: must be careful that type cast from void * is valid!

void jhcSocial::local_platform (void *soma, const char *kind) 
{
  if (strcmp(kind, "jhcVisGrok") != 0)           // type check
    return;
  rwi = (jhcVisGrok *) soma;
  ppl  = rwi->ppl;
  body = rwi->body;
  neck = rwi->neck;
  lift = rwi->lift;
  base = rwi->base;
}


//= Set up for new run of system.

void jhcSocial::local_reset (jhcAliaNote& top)
{
  rpt = &top;
  folks = 0;
  seen = 0;
  pal = 0;
  prox = 0;
  reco = 0;
  uid = 0;
}


//= Post any spontaneous observations to attention queue.
// expected position of heads already adjusted by jhcEliRWI::adjust_heads()
// "visible" = currently tracked, not necessarily in field of view

void jhcSocial::local_volunteer ()
{
  if ((rpt == NULL) || (rwi == NULL) || !rwi->Accepting())
    return;
  if (rwi->SpeechRC() == 2)
    bind_user((rwi->tk).Speaking());
  dude_close();
  vip_seen();
  dude_seen();   
//  if (dude_close() <= 0)
//    if (vip_seen() <= 0)
//      dude_seen();   
  lost_dudes();
  wmem_heads();
}


//= Start up a new instance of some named function.
// starting time and bid are already speculatively bound by base class
// variables "desc" and "i" must be bound for macro dispatcher to run properly
// returns 1 if successful, -1 for problem, -2 if function unknown

int jhcSocial::local_start (const jhcAliaDesc& desc, int i)
{
  JCMD_SET(soc_talk);
  JCMD_SET(soc_orient);
  JCMD_SET(soc_look);
  JCMD_SET(soc_align);
  JCMD_SET(soc_approach);
  JCMD_SET(soc_retreat);
  JCMD_SET(soc_follow);
  JCMD_SET(soc_explore);
  return -2;
}


//= Check on the status of some named function.
// variables "desc" and "i" must be bound for macro dispatcher to run properly
// returns 1 if done, 0 if still working, -1 if failed, -2 if function unknown

int jhcSocial::local_status (const jhcAliaDesc& desc, int i)
{
  JCMD_CHK(soc_talk);
  JCMD_CHK(soc_orient);
  JCMD_CHK(soc_look);
  JCMD_CHK(soc_align);
  JCMD_CHK(soc_approach);
  JCMD_CHK(soc_retreat);
  JCMD_CHK(soc_follow);
  JCMD_CHK(soc_explore);
  return -2;
}


///////////////////////////////////////////////////////////////////////////
//                           Reported Events                             //
///////////////////////////////////////////////////////////////////////////

//= Make sure the user node is associated with the given head ID.

void jhcSocial::bind_user (int sp)
{
  jhcGraphlet chg;
  jhcActionTree *atree = dynamic_cast<jhcActionTree *>(rpt);
  jhcNetNode *dude, *user = atree->Human();
  const char *name;
  int t, id;

  // find related semantic network node (if any)
  if (sp <= 0)    
    return;
  dude = atree->ExtRef(sp, 1);
  if (dude == user)                              // already correct
    return;

  // get name associated with head (if any)
  t = ppl->Track(sp);
  name = ppl->Name(t);
  jprintf(1, dbg, "  ... SPEAKER ... <visual head> %s (%s)\n", dude->Nick(), name);

  // see if user needs to be changed
  id = atree->ExtRef(user, 1);
  if (((id > 0) && (id != sp)) || ((id <= 0) && atree->NameClash(user, name)))
  {
    atree->SetUser(dude);                        // already has track and name
    return;
  }

  // keep user but steal track ID (unlinks dude node if any) - no NOTEs
  atree->BuildIn(chg);
  atree->XferProps(user, dude);                  // for GC seeding
  link_track(user, t);
  atree->RevealAll(chg);
  atree->BuildIn(NULL);
}


//= Generate an event whenever any person gets inside the robot's personal space.
// pal is positive if "close" already signalled, prox is positive if "very close" signalled
// states: "X is close" where X is a person and perhaps has a name
// returns 1 if generated NOTE else 0

int jhcSocial::dude_close ()
{
  jhcMatrix hd(4);
  jhcAliaDesc *agt;
  double dist, front = (rwi->nav).Nose(), gone = 1.5 * pnear;
  int t, id, close, very, note = 0;

  // see if there is some person in view
  if ((t = rwi->ClosestFace(front)) < 0)
  { 
    prox = 0;
    pal = 0;
    return 0;
  }

  // find distance of closest person to front of robot
  id = ppl->GetID(t);
  ppl->HeadXYZ(hd, t);
  dist = rwi->FrontDist(&hd);
  close = (((dist < pnear) && (id != pal)) ? 1 : 0);
  very  = (((dist < scare) && ((prox <= 0) || (id != pal))) ? 1 : 0);

  // if something newly close or very close
  if ((close > 0) || (very > 0))
  {
    // generally make new node for person        
    if ((agt = rpt->NodeFor(ppl->GetID(t), 1)) == NULL)
      agt = rpt->NewObj("dude");
    link_track(agt, t);

    // generate NOTE telling newly achieved degree of proximity
    rpt->StartNote();
    if (very > 0) 
      rpt->NewDeg(agt, "hq", "close", "very");
    else 
      rpt->NewProp(agt, "hq", "close");
    std_props(agt, t);
    rpt->FinishNote();
    note = 1;
  }

  // adjust hysteretic signalling states
  if (dist < scare)
    prox = 1;                // "very" reported
  if (dist >= pnear)
    prox = 0;                // allow new "very" 
  if (dist < pnear)
    pal = id;                // "close" reported
  if (dist >= gone)
    pal = 0;                 // allow new "close"
  return note;
}


//= Inject NOTE saying a particular person's face has just been recognized.
// states: "X is Y"
// returns 1 if generated NOTE else 0

int jhcSocial::vip_seen ()
{
  jhcAliaDesc *agt;
  int t, prev = reco;

  // see if newly recognized person is different from last one
  if ((t = ppl->JustNamed()) >= 0)
    if ((reco = ppl->GetID(t)) != prev)
    {
      // find wmem node compatible with name or make new one
      if ((agt = rpt->Person(ppl->Name(t))) == NULL)
        if ((agt = rpt->NodeFor(ppl->GetID(t), 1)) == NULL)
          agt = rpt->NewObj("dude");
      link_track(agt, t);

      // generate NOTE about name
      rpt->StartNote();
      std_props(agt, t);
      rpt->FinishNote();
      return 1;
    }
  return 0;
}


//= Note that at least one person is present.
// does not trigger for all new arrivals, just first one after absence
// states: "X is visible"

void jhcSocial::dude_seen ()
{
  jhcAliaDesc *agt;
  UL32 prev = seen;
  int t;

  // see if now people when there were not before
  t = rwi->ClosestFace((rwi->nav).Nose());
  folks = 0;                                     // assume alone currently
  if (t < 0) 
    return;
  folks = 1;
  seen = jms_now();

  // only announce occasionally
  if ((prev == 0) || (jms_secs(seen, prev) > alone))
  {
    // generally make new node for person        
    if ((agt = rpt->NodeFor(ppl->GetID(t), 1)) == NULL)
      agt = rpt->NewObj("dude");
    link_track(agt, t);

    // generate NOTE telling of presence
    rpt->StartNote();
    std_props(agt, t);
    rpt->FinishNote();
  }
}


//= Monitor nodified people to check if they have vanished.
// states: "X is not visible" where X is the person
// actual tracking loss determined by jhcGrok::adjust_heads

void jhcSocial::lost_dudes ()
{
  int id = 0;

  while ((id = rpt->VisEnum(id, 1)) > 0)
    if (ppl->Track(id) < 0)   
    {
      rpt->StartNote();
      rpt->NewProp(rpt->NodeFor(id, 1), "hq", "visible", 1);
      rpt->FinishNote();
      rpt->VisAssoc(id, NULL, 1);                
    }
}


//= Make sure each visible head has a tag consistent with any associated node.
// overwrite blank or node-based label, does not change full name from face reco 

void jhcSocial::wmem_heads ()
{
  jhcAliaDesc *agt;
  const char *tag, *name;
  int i, id, nlim = ppl->NumPeople();

  for (i = 0; i < nlim; i++)
    if (ppl->Okay(i))
    {
      id = ppl->GetID(i);
      tag = ppl->Name(i);
      if ((agt = rpt->NodeFor(id, 1)) == NULL)
      {
        if (strchr(tag, '-') != NULL)            // node nickname
          ppl->SetName(i, "");
      }                                   
      else if ((name = rpt->Name(agt)) != NULL)
        if ((*tag == '\0') || (strchr(tag, '-') != NULL))
          ppl->SetName(i, name);                 // net-derived name
    }
}


///////////////////////////////////////////////////////////////////////////
//                        Looking For Speaker                            //
///////////////////////////////////////////////////////////////////////////

//= Start aiming camera toward most recent sound source.
// instance number and bid already recorded by base class
// returns 1 if okay, -1 for interpretation error

int jhcSocial::soc_talk0 (const jhcAliaDesc& desc, int i)
{
  if ((rwi == NULL) || (rpt == NULL) || (rwi->mic == NULL))
    return -1;
  return 1;
}


//= Continue aiming camera toward most recent speaker.
// sets up continuing request to body if not finished
// sets caux[] to sound direction, cpos[] to gaze target
// cst[i]: 0 = initialize direction
//         1 = look at head associated with sound
//         2 = look toward low head guess spot
//         3 = raise gaze toward high head guess
//         4 = return to level forward gaze
// returns 1 if done, 0 if still working, -1 for failure

int jhcSocial::soc_talk (const jhcAliaDesc& desc, int i)
{
  double ht, rads, pan, tilt, gerr, berr, h0 = 30.0, h1 = 74.0;
  int t;

  // lock to sensor cycle 
  if (!rwi->Accepting())
    return 0;
  if (rwi->Ghost())
    return NoHW(gok, i);
  if ((rwi->NeckOK() <= 0) || (rwi->BaseOK() <= 0) || (rwi->MicOK() <= 0))
    return err_body();
  ht = lift->Height();

  // possibly announce entry and set likely lowest head position
  if (cst[i] <= 0)
  {
    if ((rwi->mic)->VoiceStale() > recent)
      return -1;

// check for recent talking head

    caux[i] = (rwi->mic)->VoiceDir();
    rads = D2R * (caux[i] + 90.0);
    cpos[i].SetVec3(pdist * cos(rads), pdist * sin(rads), h0);
    cst[i] = 2;
  }
  else 
    base->AdjustAng(caux[i]);   
    
  // always check for head aligned with sound direction (speaker = user)
  if ((t = rwi->HeadAlong(cpos[i], caux[i], sdev)) >= 0)
  {
    bind_user(ppl->GetID(t)); 
    if (cst[i] > 1)
      ct0[i] = 0;
    cst[i] = 1;
  }
  else
    base->AdjustTarget(cpos[i]);   

  // look directly at chosen spot (head or guess)
  if (cst[i] <= 2)
  {
    neck->AimFor(pan, tilt, cpos[i], ht);
    if (ct0[i] == 0)
      jprintf(2, dbg, "|- Social %d: slew to %s at %d degs\n", 
              cbid[i], ((cst[i] == 1) ? "head" : "sound"), ROUND(pan));
    gerr = neck->GazeErr(pan, tilt);
    berr = ((side <= 0.0) ? 0.0 : fabs(pan) - side);
    if ((gerr > aimed) || (berr > 0.0))
    {
      if (chk_neck(i, gerr + berr) > 0)
        return -1;
      neck->GazeTarget(pan, tilt, gsp, cbid[i]);
      if (berr > 0.0)
        base->TurnTarget(((pan >= 0.0) ? side : -side), bsp, cbid[i]);  
      return 0;
    }
    if (cst[i] == 1)
      return 1;
    cpos[i].SetZ(h1);
    ct0[i] = 0;
    cst[i] = 3;
    jprintf(2, dbg, "|- Social %d: rise for head\n", cbid[i]);
  }

  // raise gaze slowly toward highest head position
  if (cst[i] == 3)
  {
    if ((gerr = neck->GazeErr(cpos[i], ht)) > aimed)
    {
      if (chk_neck(i, gerr) > 0)
        return -1;
      neck->GazeAt(cpos[i], ht, rsp, cbid[i]);
      return 0;
    }
    ct0[i] = 0;
    cst[i] = 4;
    jprintf(2, dbg, "|- Social %d: neutral gaze\n", cbid[i]);
  }

  // give up on person and set default gaze
  if ((gerr = neck->GazeErr(0.0, 0.0)) > aimed)
  {
    if (chk_neck(i, gerr) > 0)
      return -1;
    neck->GazeTarget(0.0, 0.0, rsp, cbid[i]);
    return 0;
  }
  return 1;
}


///////////////////////////////////////////////////////////////////////////
//                     Orienting Toward People                           //
///////////////////////////////////////////////////////////////////////////

//= Start aiming camera so person is visible.
// instance number and bid already recorded by base class
// returns 1 if okay, -1 for interpretation error

int jhcSocial::soc_orient0 (const jhcAliaDesc& desc, int i)
{
  if ((rwi == NULL) || (rpt == NULL))
    return -1;
  if ((cobj[i] = desc.Val("arg")) == NULL)
    return -1;
  ct0[i] = jms_now() + ROUND(1000.0 * lquit);
  return 1;
}


//= Continue aiming camera so person is visible.
// sets up continuing request to body if not finished
// returns 1 if done, 0 if still working, -1 for failure

int jhcSocial::soc_orient (const jhcAliaDesc& desc, int i)
{
  jhcMatrix targ(4);
  double pan, tilt;
  int id;

  // lock to sensor cycle 
  if ((id = rpt->VisID(cobj[i], 1)) <= 0)
    return err_person(cobj[i]);
  if (!rwi->Accepting())
    return 0;
  if (rwi->Ghost())
    return NoHW(gok, i);
  if ((rwi->NeckOK() <= 0) || (rwi->BaseOK() <= 0) || (rwi->MicOK() <= 0))
    return err_body();

  // see if timeout then check if person is still there 
  if (jms_diff(jms_now(), ct0[i]) > 0)
    return -1;
  if (ppl->HeadXYZ(targ, ppl->Track(id)) <= 0)
    return -1;

  // re-issue basic command if face not in view
  neck->AimFor(pan, tilt, targ, lift->Height());
  if ((fabs(pan) <= ptol) && (fabs(tilt) <= ttol))
    return 1;
  if (cst[i] <= 0)
  {
    jprintf(2, dbg, "|- Social %d: gaze toward person %s\n", cbid[i], cobj[i]->Nick());
    cst[i] = 1;
  }
  rwi->WatchPerson(id, 0.0, cbid[i]);
  return 0;
}


//= Start aiming camera toward a person.
// instance number and bid already recorded by base class
// returns 1 if okay, -1 for interpretation error

int jhcSocial::soc_look0 (const jhcAliaDesc& desc, int i)
{
  if ((rwi == NULL) || (rpt == NULL))
    return -1;
  if ((cobj[i] = desc.Val("arg")) == NULL)
    return -1;
  ct0[i] = jms_now() + ROUND(1000.0 * lquit);
  return 1;
}


//= Continue aiming camera toward a person until close enough.
// sets up continuing request to body if not finished
// returns 1 if done, 0 if still working, -1 for failure

int jhcSocial::soc_look (const jhcAliaDesc& desc, int i)
{
  int id;

  // lock to sensor cycle 
  if ((id = rpt->VisID(cobj[i], 1)) <= 0)
    return err_person(cobj[i]);
  if (!rwi->Accepting())
    return 0;
  if (rwi->Ghost())
    return NoHW(gok, i);
  if ((rwi->NeckOK() <= 0) || (rwi->BaseOK() <= 0))
    return err_body();

  // see if timeout then check if person is still there 
  if (jms_diff(jms_now(), ct0[i]) > 0)
    return -1;
  if (ppl->Track(id) < 0)
    return -1;

  // re-issue basic command if face not centered
  if (rwi->PersonErr(id) <= aimed)              
    return 1;
  if (cst[i] <= 0)
  {
    jprintf(2, dbg, "|- Social %d: look directly at person %s\n", cbid[i], cobj[i]->Nick());
    cst[i] = 1;
  }
  rwi->WatchPerson(id, 0.0, cbid[i]);
  return 0;
}


//= Start turning body until look straight at person.
// instance number and bid already recorded by base class
// returns 1 if okay, -1 for interpretation error

int jhcSocial::soc_align0 (const jhcAliaDesc& desc, int i)
{
  if ((rwi == NULL) || (rpt == NULL))
    return -1;
  if ((cobj[i] = desc.Val("arg")) == NULL)
    return -1;
  ct0[i] = jms_now() + ROUND(1000.0 * bquit);    // longer for body
  return 1;
}


//= Continue turning body until look straight at person.
// sets up continuing request to body if not finished
// returns 1 if done, 0 if still working, -1 for failure

int jhcSocial::soc_align (const jhcAliaDesc& desc, int i)
{
  jhcMatrix targ(4);
  int id;

  // lock to sensor cycle 
  if ((id = rpt->VisID(cobj[i], 1)) <= 0)
    return err_person(cobj[i]);
  if (!rwi->Accepting())
    return 0;
  if (rwi->Ghost())
    return NoHW(gok, i);
  if ((rwi->NeckOK() <= 0) || (rwi->BaseOK() <= 0))
    return err_body();

  // see if timeout then check if person is still there
  if (jms_diff(jms_now(), ct0[i]) > 0)
    return -1;
  if (ppl->HeadXYZ(targ, ppl->Track(id)) <= 0)
    return -1;

  // re-issue basic command if face not centered and body aligned
  if ((rwi->PersonErr(id) <= aimed) && (fabs(targ.PanVec3() - 90.0) <= btol)) 
    return 1;
  if (cst[i] <= 0)
  {
    jprintf(2, dbg, "|- Social %d: orient body toward person %s\n", cbid[i], cobj[i]->Nick());
    cst[i] = 1;
  }
  rwi->WatchPerson(id, btol, cbid[i]);
  return 0;
}


///////////////////////////////////////////////////////////////////////////
//                      Moving Relative to People                        //
///////////////////////////////////////////////////////////////////////////

//= Start going toward a person.
// instance number and bid already recorded by base class
// returns 1 if okay, -1 for interpretation error

int jhcSocial::soc_approach0 (const jhcAliaDesc& desc, int i)
{
  if ((rwi == NULL) || (rpt == NULL))
    return -1;
  if ((cobj[i] = desc.Val("arg")) == NULL)
    return -1;
  ct0[i] = jms_now();        // for overall timeout
  ccnt[i] = 0;               // for chk_base progress
  return 1;
}


//= Continue approaching a person until close enough.
// sets up continuing request to body if not finished
// returns 1 if done, 0 if still working, -1 for failure

int jhcSocial::soc_approach (const jhcAliaDesc& desc, int i)
{
  jhcMatrix targ(4);
  double xs, td, ta, off, dtol = 2.0;
  int id;

  // lock to sensor cycle 
  if ((id = rpt->VisID(cobj[i], 1)) <= 0)
    return err_person(cobj[i]);
  if (!rwi->Accepting())
    return 0;
  if (rwi->Ghost())
    return NoHW(gok, i);
  if ((rwi->NeckOK() <= 0) || (rwi->BaseOK() <= 0))
    return err_body();

  // see if timeout then check if person is still there 
  if ((xs = jms_elapsed(ct0[i])) > aquit)
  {
    jprintf(1, dbg, " { soc_approach: timeout %3.1f secs }\n", xs);
    return -1;
  }
  if (ppl->HeadXYZ(targ, ppl->Track(id)) <= 0)
  {
    jprintf(1, dbg, " { soc_approach: lost person %s }\n", cobj[i]->Nick()); 
    return -1;
  }

  // get heading and distance to target
  td = targ.PlaneVec3();
  ta = targ.PanVec3() - 90.0;

  // re-issue basic command (drive forward if orientation okay)
  if (cst[i] <= 0)
  {
    jprintf(2, dbg, "|- Social %d: approach person %s\n", cbid[i], cobj[i]->Nick()); 
    cst[i] = 1;
  }
  rwi->WatchPerson(id, 0.0, cbid[i]);
  rwi->MapPath(cbid[i]);
  rwi->ServoPolar(td, ta, cozy, 1.0, cbid[i]);

  // see if close enough yet
  off = rwi->FrontDist(td, ta);
  jprintf(3, dbg, "  off = %3.1f\n", off);
  if (fabs(off - cozy) > dtol)
  {
    // check if not making progress 
    if (chk_base(i, off) <= 0)
      return 0;
    jprintf(2, dbg, "    stuck: off = %3.1f\n", off);
    return -1;
  }
  return 1;                                      // success
}


//= Start going away from a person.
// instance number and bid already recorded by base class
// returns 1 if okay, -1 for interpretation error

int jhcSocial::soc_retreat0 (const jhcAliaDesc& desc, int i)
{
  if ((rwi == NULL) || (rpt == NULL))
    return -1;
  if ((cobj[i] = desc.Val("arg")) == NULL)
    return -1;
  ct0[i] = jms_now() + ROUND(10000.0 * aquit);
  return 1;
}


//= Continue backing away from a person until far enough.
// sets up continuing request to body if not finished
// returns 1 if done, 0 if still working, -1 for failure

int jhcSocial::soc_retreat (const jhcAliaDesc& desc, int i)
{
  jhcMatrix targ(4);
  double xs, td, ta, off, safe = 1.2 * cozy, dtol = 2.0;
  int id;

  // lock to sensor cycle 
  if ((id = rpt->VisID(cobj[i], 1)) <= 0)
    return err_person(cobj[i]);
  if (!rwi->Accepting())
    return 0;
  if (rwi->Ghost())
    return NoHW(gok, i);
  if ((rwi->NeckOK() <= 0) || (rwi->BaseOK() <= 0))
    return err_body();

  // see if timeout then check if person is still there 
  if ((xs = jms_elapsed(ct0[i])) > 0.0)
  {
    jprintf(1, dbg, " { soc_retreat: timeout %3.1f secs [%3.1f] }\n", aquit + xs, aquit);
    return -1;
  }
  if (ppl->HeadXYZ(targ, ppl->Track(id)) <= 0)
  {
    jprintf(1, dbg, " { soc_retreat: lost person %s }\n", cobj[i]->Nick()); 
    return -1;
  }

  // get heading and distance to target, check if done
  td = targ.PlaneVec3();
  ta = targ.PanVec3() - 90.0;
  off = rwi->FrontDist(td, ta);
  if ((fabs(off - safe) <= dtol) && (fabs(ta) <= direct))
    return 1;

  // re-issue basic command (drive forward if orientation okay)
  if (cst[i] <= 0)
  {
    jprintf(2, dbg, "|- Social %d: retreat from person %s\n", cbid[i], cobj[i]->Nick());
    cst[i] = 1;
  }
  rwi->WatchPerson(id, 0.0, cbid[i]);
  rwi->MapPath(cbid[i]);
  rwi->ServoPolar(td, ta, safe, 1.0, cbid[i]);
  return 0;
}


//= Start following a person.
// instance number and bid already recorded by base class
// returns 1 if okay, -1 for interpretation error

int jhcSocial::soc_follow0 (const jhcAliaDesc& desc, int i)
{
  if ((rwi == NULL) || (rpt == NULL))
    return -1;
  if ((cobj[i] = desc.Val("arg")) == NULL)
    return -1;
  return 1;
}


//= Continue following a person and complain if too far.
// sets up continuing request to body if not finished
// returns 1 if done, 0 if still working, -1 for failure

int jhcSocial::soc_follow (const jhcAliaDesc& desc, int i)
{
  jhcAliaDesc *agt = desc.Val("arg");
  jhcMatrix targ(4);
  double td, ta;
  int id;
  
  // lock to sensor cycle 
  if ((id = rpt->VisID(cobj[i], 1)) <= 0)
    return err_person(cobj[i]);
  if (!rwi->Accepting())
    return 0;
  if (rwi->Ghost())
    return NoHW(gok, i);
  if ((rwi->NeckOK() <= 0) || (rwi->BaseOK() <= 0))
    return err_body();

  // check if person is still there 
  if (ppl->HeadXYZ(targ, ppl->Track(id)) <= 0)
  {
    jprintf(1, dbg, " { soc_follow: lost person %s }\n", cobj[i]->Nick()); 
    return -1;
  }

  // get heading and distance to target, complain if too far
  ta = targ.PanVec3() - 90.0;
  if ((td = rwi->FrontDist(&targ)) > worry)
  {
    rpt->StartNote();
    rpt->NewProp(agt, "hq", "far away");
    rpt->FinishNote();
  }

  // re-issue basic command (drive forward if orientation okay)
  if (cst[i] <= 0)
  {
    jprintf(2, dbg, "|- Social %d: follow person %s\n", cbid[i], cobj[i]->Nick());
    cst[i] = 1;
  }
  rwi->WatchPerson(id, 0.0, cbid[i]);
  rwi->MapPath(cbid[i]);
  rwi->ServoPolar(td, ta, ideal, 1.5, cbid[i]);
  return 0;
}


///////////////////////////////////////////////////////////////////////////
//                          Explore Environment                          //
///////////////////////////////////////////////////////////////////////////

//= Start wandering aimlessly for a while.
// instance number and bid already recorded by base class
// returns 1 if okay, -1 for interpretation error

int jhcSocial::soc_explore0 (const jhcAliaDesc& desc, int i)
{
  if ((rwi == NULL) || (rpt == NULL))
    return -1;
  ct0[i] = jms_now();
  return 1;
}


//= Continue wandering aimlessly for a while. 
// returns 1 if done, 0 if still working, -1 for failure

int jhcSocial::soc_explore (const jhcAliaDesc& desc, int i)
{
  double run, tol = 1.0;

  // lock to sensor cycle
  if (!rwi->Accepting())
    return 0;
  if (rwi->Ghost())
    return NoHW(gok, i);
  if ((rwi->BaseOK() <= 0) || (rwi->NeckOK() <= 0))
    return err_body();

  // possibly announce entry
  if (cst[i] <= 0)
  {
    jprintf(2, dbg, "|- Social %d: wander\n", cbid[i]);
    cst[i] = 1;
  }

  // always timeout but prefer ending when facing open space
  run = jms_elapsed(ct0[i]);
  if (run > (1.2 * wtime))
    cst[i] = 3;                        // end now
  if ((run > wtime) && (body->RngStatic() > open))
    cst[i] = 2;                        // gaze up

  // generally go forward as long as obstacles fairly far away 
  if (cst[i] <= 1)
  {
    rwi->MapPath(cbid[i]);
    rwi->Explore(xsp, cbid[i]);          
    return 0;
  }

  // stop and look upwards (for people) at end 
  if (cst[i] == 2)
  {
    base->Park(cbid[i]);
    neck->GazeTarget(0.0, wang, 0.5, cbid[i]);
    if (neck->TiltErr(wang) <= tol)            
      cst[i] = 3;                      // end now
  }

  // possibly announce end
  if (cst[i] >= 3)
  {
    jprintf(1, dbg, " { soc_wander: timeout %3.1f secs [%3.1f] }\n", jms_elapsed(ct0[i]), wtime);
    return 1;
  }
  return 0;
}


///////////////////////////////////////////////////////////////////////////
//                             Utilities                                 //
///////////////////////////////////////////////////////////////////////////

//= Check for lack of substantial neck angle change over given time.
// ct0[i] holds timestamp of last cycle when progress was made
// returns 1 if at asymptote, 0 if still moving toward goal

int jhcSocial::chk_neck (int i, double err)
{
  double chg = cerr[i] - err, prog = 1.0, tim = 0.5;       // 0.1 deg about 15 cycles

  // check for some progress
  if ((ct0[i] == 0) || (chg >= prog))
  {
    cerr[i] = err;
    ct0[i] = jms_now();                // reset timer once movement starts
    return 0;
  }

  // no progress
  if (chg < 0.0)                       // only accumulate small positive steps
    cerr[i] = err;
  if (jms_elapsed(ct0[i]) > tim)
    return 1;
  return 0;
}


//= Check for lack of substantial base motion over given time.
// ccnt[i] holds total cycles when in control but no progress
// returns 1 if at asymptote, 0 if still moving toward goal

int jhcSocial::chk_base (int i, double err)
{
  double chg = cerr[i] - err, prog = 0.5;        // 0.5" over about 1 sec
  int tim = 30;                      
  
  // record cycle timestamp but ignore err if in saccade
  if (rwi->Survey())
    return 0;

  // check for some progress
  if ((ccnt[i] <= 0) || (chg >= prog))
  {
    cerr[i] = err;
    ccnt[i] = 0;                       // reset count once movement starts
    return 0;
  }

  // no progress
  if (chg < 0.0)                       // only accumulate small positive steps
    cerr[i] = err;
  ccnt[i] += 1;
  return((ccnt[i] > tim) ? 1 : 0);
}


///////////////////////////////////////////////////////////////////////////
//                          Semantic Messages                            //
///////////////////////////////////////////////////////////////////////////

//= Complain about the body not working.
// <pre>
//   NOTE[ fcn-1 -lex-  work
//               -fcn-> act-1
//         act-1 -neg-  1
//               -agt-> obj-1
//         ako-1 -lex-  body
//               -ako-> obj-1
//               -wrt-> self-1 ]
// </pre>
// always returns -1 for convenience

int jhcSocial::err_body ()
{
  jhcAliaDesc *part, *own, *arm, *fail;

  rpt->StartNote();
  part = rpt->NewObj("sys");
  own = rpt->NewProp(part, "ako", "body");
  rpt->AddArg(own, "wrt", rpt->Self());
  arm = rpt->Resolve(part);                      // find or make part
  fail = rpt->NewAct("work", 1);
  rpt->AddArg(fail, "agt", arm);                 // mark as not working
  rpt->FinishNote(fail);
  return -1;
}


//= Complain that person is not visible.
// <pre>
//   NOTE[ act-1 -lex-  see
//               -neg-  1
//               -agt-> self-1
//               -obj-> dude-1 ]
// </pre>
// always returns -1 for convenience

int jhcSocial::err_person (jhcAliaDesc *dude)
{
  jhcAliaDesc *fail;

  if (dude == NULL)
    return -1;
  rpt->StartNote();
  fail = rpt->NewAct("see", 1);
  rpt->AddArg(fail, "agt", rpt->Self());
  rpt->AddArg(fail, "obj", dude);
  rpt->FinishNote(fail);
  return -1;
}


//= Associate some agent node with a particular track index (not ID).
// removes visibility from any old node but does not add it to agt

void jhcSocial::link_track (jhcAliaDesc *agt, int t)
{
  int id = ppl->GetID(t);
  jhcAliaDesc *old = rpt->NodeFor(id, 1);
  const char *tag;

  // associate id for track with given node (if changed)
  if (agt != old)
  {
    rpt->NewProp(old, "hq", "visible", 1, -1.0);     // no NOTE 
    rpt->VisAssoc(id, agt, 1);
  }

  // mark as drawable with some label
  tag = ppl->Name(t);
  if (*tag == '\0')
    ppl->SetName(t, agt->Nick());
  rpt->NewFound(agt);                            // eligible for FIND
}


//= Add names to node and, if newly created, personhood and visibility facts.
// NOTE: this should be called after StartNote

void jhcSocial::std_props (jhcAliaDesc *agt, int t)
{
  char first[80];
  const char *name = ppl->Name(t);
  char *end;

  // add full name and first name (if needed)
  if ((name != NULL) && (*name != '\0') && (strchr(name, '-') == NULL))
  {
    rpt->NewProp(agt, "name", name, 0, 1.0, 1);
    strcpy_s(first, name);
    if ((end = strchr(first, ' ')) != NULL)
    {
      *end = '\0';
      rpt->NewProp(agt, "name", first, 0, 1.0, 1);         
    }
  }

  // basic item category and state (for new nodes)
  rpt->NewProp(agt, "ako", "person", 0, 1.0, 1);
  rpt->NewProp(agt, "hq", "visible", 0, 1.0, 1);
}



