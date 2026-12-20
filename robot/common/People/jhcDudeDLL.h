// jhcDudeDLL.h : direct detection and tracking of people from RGB image
//
// Written by Jonathan H. Connell, jconnell@alum.mit.edu
//
///////////////////////////////////////////////////////////////////////////
//
// Copyright 2026 Etaoin Systems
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

#pragma once

#include "jhcGlobal.h"

#include "Data/jhcImg.h"               // common video
#include "Data/jhcParam.h"
#include "Face/jhcFRecoDLL.h"
#include "Processing/jhcDraw.h"
#include "Processing/jhcLabel.h"

#include "Depth/jhcAreaMap.h"          // common robot
#include "Geometry/jhcMatrix.h"        

#include "People/jhcPeople.h"


//= Direct detection and tracking of people from RGB image.
// includes vestigal overhead map generator for graphic routines (only)
// also spontaneously runs face recognition and assigns names
// invalid people have gone[] < 0

class jhcDudeDLL : public jhcPeople, private jhcDraw, private jhcLabel
{
// PRIVATE MEMBER VARIABLES
private:
  static const int tmax = 8;           /** Max visible people.    */
  static const int pmax = 20;          /** Max remembered people. */

  // face recognition for naming
  jhcFRecoDLL fr;

  // input image properties
  double flen;
  int iw, ih;

  // current camera pose
  double cx, cy, cz, pan, tilt;
  double cpan, span, ctilt, stilt;

  // matching visible heads to remembered people
  double dist2[pmax][tmax];

  // data for remembered people
  double head[pmax][4];                // (wx wy wz) and gaze wrt camera
  int gone[pmax];                      // cycles out of view (not tracked)
  int link[pmax];                      // current DLL head track for person 
  int id[pmax];                        // unique identifier for person
  int gcnt[pmax];                      // cycles of person looking at camera
  int wait[pmax];                      // cycles should have been visible
  int last_id;                         // most recent ID assigned

  // names for remembered people
  char name[pmax][80];                 // accepted person name from face reco
  char pend[pmax][80];                 // proposed person name from face reco
  int pcnt[pmax];                      // number of times same name proposed 
  int ucnt[pmax];                      // number of unsure recognitions
  int focus;                           // person most recently sent for reco
  int tweak;                           // person most recently trained on
  int spot;                            // person most recently named 


// PRIVATE MEMBER PARAMETERS
private:
  double fth, cozy, remote, ptol;
  int forget, vanish, idth, fix;


// PUBLIC MEMBER VARIABLES
public:
  jhcParam dps;


// PUBLIC MEMBER FUNCTIONS
public:
  // creation and initialization
  ~jhcDudeDLL ();
  jhcDudeDLL ();
  bool Enabled () const {return(fth != 0.0);}

  // processing parameter bundles 
  int Defaults (const char *fname =NULL);
  int SaveVals (const char *fname);

  // main functions
  void Reset (double f =524.0, int w =640, int h =480);
  void DudePose (const jhcMatrix& vp, const jhcMatrix& vd,
                 const jhcMatrix& cp, const jhcMatrix& cd);
  int DudeAnalyze (const jhcImg& col, const jhcImg& d16);

  // individual info
  int NumPeople (int trk =1) const {return pmax;}
  bool Okay (int i) const
    {return((i >= 0) && (i < pmax) && (gone[i] >= 0));}
  bool Visible (int i) const
    {return((i >= 0) && (i < pmax) && (gone[i] == 0));}
  int GetID (int i) const
    {return(((i >= 0) && (i < pmax)) ? id[i] : -1);}
  int Track (int id_val) const;
  int FaceCnt (int i) const 
    {return(((i >= 0) && (i < pmax)) ? 1 : 0);}
  int HeadBox (jhcRoi& box, int i);
  int HeadXYZ (jhcMatrix& full, int i) const;
  void SetVis (int i, int ok) {}
  void SetXYZ (int i, jhcMatrix& pos);

  // face recognition 
  void SetFaceDir (const char *dir, const char *sub)
    {fr.SetDir("%s%s", dir, sub);}
  int LoadFaceDB (const char *fname =NULL, int append =0)
    {return fr.LoadDB(fname, append);}
  int JustNamed () const {return spot;}
  const char *Name (int i) const 
    {return(((i < 0) || (i >= pmax) || (gone[i] < 0)) ? NULL : name[i]);}
  void SetName (int i, const char *tag)
    {if ((i >= 0) && (i < pmax)) strcpy_s(name[i], tag);}

  // eye contact
  int AnyGaze () const;
  int GazeNew () const;
  bool Interest (jhcMatrix& xyz, int iw =640, int ih =480);

  // debugging graphics
  void DudeView (jhcImg& dest, int talk =0);
  void DudeMap (jhcImg& dest, const jhcAreaMap *ohd, int talk =0);
  void ChestMap (jhcImg& dest, const jhcAreaMap *ohd) const;
  void OmegaMap (jhcImg& dest, const jhcAreaMap *ohd);
  void GazeMap (jhcImg& dest, const jhcAreaMap *ohd);


// PRIVATE MEMBER FUNCTIONS
private:
  // processing parameters
  int dude_params (const char *fname);

  // object permanence
  void update_heads ();
  double world_coords (double& wx, double& wy, double& wz, int t) const;
  int img_coords (double& ix, double &iy, double wx, double wy, double wz) const;
  void revive_heads ();
  void create_heads ();
  int recycle_entry (double d2) const;
  void prune_heads ();
  void rem_dude (int i);

  // face recognition
  int update_name ();
  int choose_person ();

};
