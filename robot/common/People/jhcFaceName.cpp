// jhcFaceName.cpp : assigns names to all people tracks based on face recognition
//
// Written by Jonathan H. Connell, jconnell@alum.mit.edu
//
///////////////////////////////////////////////////////////////////////////
//
// Copyright 2020 IBM Corporation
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

#include <string.h>

#include "People/jhcFaceName.h"


///////////////////////////////////////////////////////////////////////////
//                      Creation and Initialization                      //
///////////////////////////////////////////////////////////////////////////

//= Default destructor does necessary cleanup.

jhcFaceName::~jhcFaceName ()
{
}


//= Default constructor initializes certain values.

jhcFaceName::jhcFaceName ()
{
  midx = 320.0;
  Defaults();
  Reset();
}


///////////////////////////////////////////////////////////////////////////
//                         Processing Parameters                         //
///////////////////////////////////////////////////////////////////////////

//= Parameters used for selecting and updating faces of people.

int jhcFaceName::name_params (const char *fname)
{
  jhcParam *ps = &nps;
  int ok;

  ps->SetTag("face_name", 0);
  ps->NextSpec4( &idth,  3, "ID repeat for name copy");
  ps->NextSpec4( &fix,  10, "ID unsure for update (0 = never)");
  ok = ps->LoadDefs(fname);
  ps->RevertAll();
  return ok;
}


///////////////////////////////////////////////////////////////////////////
//                           Parameter Bundles                           //
///////////////////////////////////////////////////////////////////////////

//= Read all relevant defaults variable values from a file.

int jhcFaceName::Defaults (const char *fname)
{
  int ok = 1;

  ok &= name_params(fname);
  ok &= fr.Defaults(fname);
  ok &= jhcHeadGaze::Defaults(fname);
  return ok;
}


//= Write current processing variable values to a file.

int jhcFaceName::SaveVals (const char *fname)
{
  int ok = 1;

  ok &= nps.SaveVals(fname);
  ok &= fr.SaveVals(fname);
  ok &= jhcHeadGaze::SaveVals(fname);
  return ok;
}


///////////////////////////////////////////////////////////////////////////
//                              Main Functions                           //
///////////////////////////////////////////////////////////////////////////

//= Reset state for the beginning of a sequence.
// will reset depth-based person finder/track if local <= 0

void jhcFaceName::Reset (int local)
{
  int i;

  // reset person name data and counts
  for (i = 0; i < pmax; i++)
  {
    name[i][0] = '\0';
    pend[i][0] = '\0';
    pcnt[i] = 0;
    ucnt[i] = 0;
  }

  // reset subject of interest and last new identification
  focus = -1;
  spot = -1;                 

  // reset base class and face reco DNN
  jhcHeadGaze::Reset();
  fr.Reset();

  // possibly reset person finder/tracker
  if (local <= 0)
    jhcStare3D::Reset();
}


//= Change the position and orientation (p, t, r) of the single depth sensor.
// Note: legacy function for older code projects

void jhcFaceName::SetPose (const jhcMatrix& pos, const jhcMatrix& dir, int full)
{
  if (full <= 0)
  {
    SetCam(0, 0.0, 0.0, pos.Z(), 90.0, dir.T(), dir.R());  // points along y for detection
    ScanEmbed(dir.P() - 90.0, pos.X(), pos.Y());           // to restore world coordinates
  }
  else
  {
    SetCam(0, pos, dir);
    ScanEmbed();
  }
}


//= Do all visual processing necessary for a single sensor system.
// assumes DudePose() called and overhead map is ready via MapBuild()

int jhcFaceName::DudeAnalyze (const jhcImg& col, const jhcImg& d16)
{
  // find people from depth image (assumes "map" already built)
  jhcStare3D::Analyze();

  // look for faces associated with heads
  ScanRGB(col, d16);
  DoneRGB();

  // identify people from faces
  midx = 0.5 * col.XDim();
  FindNames();
  return 1;
}


//= Keep trying to identify any faces found and update the database if needed.
// harvests results of last cycle (if any) then picks new face to recognize
// updates info in jhcBodyData structure associated with relevant track
// more useful than Analyze in situations where multiple sensors are being fused
// assumes "fr" (jhcFRecoDLL) has had its database loaded already
// NOTE: must first run Ingest() and Analyze() then ScanRGB() and DoneRGB()

int jhcFaceName::FindNames (int trk)
{
  int i, n = PersonLim(trk);

  // clear local member data on any new head tracks 
  n = __min(n, pmax);
  for (i = 0; i < n; i++)
   if (!PersonOK(i, trk))              // tracks that are no longer good (changed 2026)
    {
      name[i][0] = '\0';        
      pend[i][0] = '\0';        
      pcnt[i] = 0;      
      ucnt[i] = 0;   
    }

  // if last recognition done then pick a new face to try
  if (update_name(trk) > 0)
    if ((focus = query_track(trk)) >= 0)
      fr.Submit(GetCrop(focus), GetFace(focus));
  return 1;
}


//= Try to recognize face associated with some track to get name.
// person under investigation was stored in variable "focus"
// returns 1 if all action finished, 0 if waiting on recognition still

int jhcFaceName::update_name (int trk)
{
  jhcBodyData *p;
  const char *who;
  int reco;

  // nothing newly named or updates
  spot = -1;
  tweak = -1;

  // see if recognizer done with last face submitted (if any)
  if (focus < 0)
    return 1;
  if ((reco = fr.Check()) <= -2)       // still processing
    return 0;
  if (reco <= 0)                       // no name to work with
    return 1;

  // update consecutive count for same name
  who = fr.Name();
  if (strcmp(who, pend[focus]) == 0)
    pcnt[focus] += 1;
  else
    pcnt[focus] = 1;

  // possibly promote pending name to confident name (if none yet or "dude-28")
  strcpy_s(pend[focus], who);
  if ((pcnt[focus] >= idth) && 
      ((name[focus][0] == '\0') || (strchr(name[focus], '-') != NULL)))
  {
    spot = focus;
    strcpy_s(name[focus], who);
    p = RefPerson(focus, trk);         // copy to track if no tag yet
    if ((p->tag)[0] == '\0')
      strcpy_s(p->tag, who);                       
  }

  // update number of consecutive "unsure" identifications
  if ((pcnt[focus] >= idth) && (reco == 1))
    ucnt[focus] += 1;
  else
    ucnt[focus] = 0;                   // clamp to zero if ID changing

  // possibly add most recent example to list of vectors
  // ID must be reliable and long list of unsure IDs
  if (pcnt[focus] >= idth) 
    if ((fix > 0) && (ucnt[focus] >= fix))
    {
      tweak = focus;
      fr.TouchUp(name[focus]);
      ucnt[focus] = 0;                 // wait before adding again
    }
  return 1;
}


//= Choose some face among current detections to try to identify next.
// concentrates on closest un-named person since reco can be slow (93 ms on CPU = 3 frames)
// "pend" is most recent proposed name, "pcnt" is how many times in a row this has been chosen
// "ucnt" is number of consecutive likely but non-confident recognitions of this person
// returns tracker index, -1 if nothing

int jhcFaceName::query_track (int trk) 
{
  int i, n = PersonLim(trk), best = 0, win = -1;

  // look for biggest un-named frontal head
  n = __min(n, pmax);
  for (i = 0; i < n; i++)
    if (PersonOK(i, trk) && !Named(i, trk) && Frontal(i))
      if (GetSize(i) > best)
      {
        win = i;
        best = GetSize(i);
      }

  // otherwise look for frontal head with lowest pcnt
  if (win < 0)
    for (i = 0; i < n; i++)
      if (PersonOK(i, trk) && Frontal(i))
        if ((win < 0) || (pcnt[i] < best))
        {
          win = i;
          best = pcnt[i];
        }
  return win;
}


///////////////////////////////////////////////////////////////////////////
//                             Eye Contact                               //
///////////////////////////////////////////////////////////////////////////

//= Preferred gaze is toward person closest to center of color image.
// restricted to geometric people who have been validated by having a face
// returns false if none, else binds full 3D head coordinates (in inches)

bool jhcFaceName::Interest (jhcMatrix& xyz, int iw, int ih) 
{
  jhcMatrix rel(4);
  jhcRoi box;
  double dx, dy, d2, best, hoff = 0.4 * iw, voff = 0.4 * ih;
  int i, hw = iw >> 1, hh = ih >> 1, n = PersonLim(), win = -1;

  // find valid people which are currently detected
  SetColorGeom();
  for (i = 0; i < n; i++)
    if (PersonOK(i))
      if (FaceCnt(i) > 0)
      {
        // get center of bounding box in color image
        BeamCoords(rel, *GetPerson(i));
        if (ImgCylinder(box, rel, 8.0, 8.0) < 0)
          continue;

        // get offset from center of image
        dx = box.RoiMidX() - hw;
        dy = box.RoiMidY() - hh;
        d2 = dx * dx + dy * dy;

        // check if likely in view and middlemost
        if ((fabs(dx) <= hoff) && (fabs(dy) <= voff)) 
          if ((win < 0) || (d2 < best))
          {
            win = i;
            best = d2;
          }
      }

  // load up 3D postion if something adequate was found
  if (win < 0)
    return false;
  xyz.Copy(*GetPerson(win));
  return true;
}


///////////////////////////////////////////////////////////////////////////
//                          Debugging Graphics                           //
///////////////////////////////////////////////////////////////////////////

//= Show labelled boxes around person heads in frontal (color image) view.
// color: magenta = tracked, cyan = detected, yellow = newest staring, green = speaker
// each head labelled with person first name (if known) else with unique ID

void jhcFaceName::DudeView (jhcImg& dest, int talk) 
{
  int t, hc, nt = PersonLim(), gz = GazeNew();

  for (t = 0; t < nt; t++)
//    if (PersonState(t) > 0)          // cf. old jhcSocial wmem_heads + link_track
    {
      if (PersonID(t) == talk) 
        hc = 2;                        // green   = speaker
      else if (t == gz)
        hc = 3;                        // yellow  = newest direct gaze
      else if (FaceCnt(t) > 0)
        hc = 5;                        // magenta = only if face seen
      else 
        continue;
      PersonCam(dest, t, 0, 1, 0, hc);
    }
  FacesCam(dest);                      // cyan    = faces
}


//= Show labelled boxes around person heads in overhead map view.
// each head labelled with person first name (if known) else with unique ID
// Note: ignores "ohd" and assumes computed by self in base class

void jhcFaceName::DudeMap (jhcImg& dest, const jhcAreaMap *ohd, int talk) 
{
  dest.Clone(map);
  AllHeads(dest);                      // magenta = most
  ShowID(dest, talk);                  // cyan    = speaker
}


//= Show overhead map of heads and gaze directions.
// Note: ignores "ohd" and assumes computed by self in base class

void jhcFaceName::GazeMap (jhcImg& dest, const jhcAreaMap *ohd) 
{
  dest.Clone(map);
  CamLoc(dest, 0);
  AllHeads(dest);
  AllGaze(dest);
}


//= Show person head and shoulders in overhead map view.
// Note: ignores "ohd" and assumes computed by self in base class

void jhcFaceName::OmegaMap (jhcImg& dest, const jhcAreaMap *ohd) 
{
  dbg = 1;
  dest.SetSize(map);
  HeadLevels(dest);
  ShowHeads(dest, dude, NumPotential(), 0, 8.0, -7);
}


