// jhcDudeDLL.cpp : direct detection and tracking of people from RGB image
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

#include <math.h>
#include <string.h>
#include <stdio.h>

#include "People/dude_trk.h"
#include "People/jhcDudeDLL.h"


///////////////////////////////////////////////////////////////////////////
//                      Creation and Initialization                      //
///////////////////////////////////////////////////////////////////////////

//= Default destructor does necessary cleanup.

jhcDudeDLL::~jhcDudeDLL ()
{
  dude_done();
}


//= Default constructor initializes certain values.

jhcDudeDLL::jhcDudeDLL ()
{
  Defaults();
  Reset();
}


///////////////////////////////////////////////////////////////////////////
//                         Processing Parameters                         //
///////////////////////////////////////////////////////////////////////////

//= Parameters used for something.

int jhcDudeDLL::dude_params (const char *fname)
{
  jhcParam *ps = &dps;
  int ok;

  ps->SetTag("dude_vals", 0);
  ps->NextSpecF( &fth,       0.0, "Face thresh (0:depth, neg:half)");  // 0.75 standard  
  ps->NextSpecF( &cozy,     48.0, "Max dist head revive (in)");
  ps->NextSpec4( &vanish,  100,   "Max occlusion time (cyc)");         // 3.3 sec 
  ps->NextSpec4( &forget, 2000,   "Erase head missing (cyc)");         // 1.1 min 
  ps->NextSpecF( &remote,  200.0, "Erase head too far (in)");          // 16.7 ft
  ps->NextSpecF( &ptol,     15.0, "Staring tolerance (deg)");

  ps->NextSpec4( &idth,      3,   "ID repeats for name copy");
  ps->NextSpec4( &fix,      10,   "ID unsure for update (0 = never)");
  ok = ps->LoadDefs(fname);
  ps->RevertAll();
  return ok;
}


///////////////////////////////////////////////////////////////////////////
//                           Parameter Bundles                           //
///////////////////////////////////////////////////////////////////////////

//= Read all relevant defaults variable values from a file.

int jhcDudeDLL::Defaults (const char *fname)
{
  int ok = 1;

  ok &= dude_params(fname);
  ok &= fr.Defaults(fname);
  return ok;
}


//= Write current processing variable values to a file.

int jhcDudeDLL::SaveVals (const char *fname) 
{
  int ok = 1;

  ok &= dps.SaveVals(fname);
  ok &= fr.SaveVals(fname);
  return ok;
}


///////////////////////////////////////////////////////////////////////////
//                              Main Functions                           //
///////////////////////////////////////////////////////////////////////////

//= Reset state for the beginning of a sequence.

void jhcDudeDLL::Reset (double f, int w, int h)
{
  int i, half = ((fth < 0.0) ? 1 : 0);

  // remember input color image properties
  flen = f;
  iw = w;
  ih = h;

  // configure basic person detection and tracking
  dude_init(flen, iw, ih, half, fabs(fth), tmax);

  // remembered collection (no valid people yet)
  for (i = 0; i < pmax; i++)
    gone[i] = -1;          
  last_id = 0;

  // reset subject of interest and last new face identification
  fr.Reset();
  focus = -1;
  spot = -1;                 
}


//= Remember position of color camera when image was acquired.

void jhcDudeDLL::DudePose (const jhcMatrix& vp, const jhcMatrix& vd,
                           const jhcMatrix& cp, const jhcMatrix& cd)
{
  double rads;

  // camera position
  cx = vp.X();
  cy = vp.Y();
  cz = vp.Z();

  // viewing angles
  pan  = vd.P() - 90.0;      // zero points forward
  tilt = vd.T();

  // cached trig fcns
  rads = D2R * pan;
  cpan = cos(rads);
  span = sin(rads);
  rads  = D2R * tilt;
  ctilt = cos(rads);
  stilt = sin(rads);
}


//= Find people in given color image taken by camera (ignores any range image).
// generally calls DLL for basic detection and tracking then postprocesses results
// returns 1 if okay, 0 if bg thread stuck, -1 if not enabled

int jhcDudeDLL::DudeAnalyze (const jhcImg& col, const jhcImg& d16)
{
  jhcRoi box;
  int fx, fy, fw, fh;

  // possibly revert to depth-based person finding
  if (fth == 0.0)
    return -1;

  // start up background detection and tracking
  // then wait for detection DLL to finish (blocks)
  dude_start(col.PxlSrc(), cz, tilt);
  if (dude_rdy(100) < 0)
    return 0;

  // combine tracked heads with current world-coordinate collection 
  // similar to dude_trk.dll processing but adds object permanence
  update_heads();
  revive_heads();
  create_heads();
  prune_heads();

  // if last face recognition done then pick a new person to try
  // largely copied from jhcFaceName::FindNames() with subroutines
  if (update_name() > 0)
    if ((focus = choose_person()) >= 0)
    {
      dude_face(fx, fy, fw, fh, link[focus]); 
      box.CenterRoi(fx, fy, fw, fh);
      fr.Submit(col, box);
    }
  return 1;
}


///////////////////////////////////////////////////////////////////////////
//                          Object Permanence                            //
///////////////////////////////////////////////////////////////////////////

//= Update world-coordinates of heads with known track numbers.
// works on people tracked last cycle, increments gone count on missing

void jhcDudeDLL::update_heads ()
{
  int i, ok;

  // examine all valid people (even if not seen on the last cycle)
  for (i = 0; i < pmax; i++)
    if (gone[i] >= 0)       
    {
      // see if person is still detected or tracked
      ok = dude_ok(link[i]);
      if (ok >= 0)
      {
        head[i][3] = world_coords(head[i][0], head[i][1], head[i][2], link[i]);
        if (fabs(head[i][3]) > ptol)
          gcnt[i] = 0;       // no longer staring
        else if (ok == 0)
          gcnt[i] = 1;       // staring during first detection
        else
          gcnt[i] += 1;      // still staring
        gone[i] = 0;
      }
      else                   // person no longer visible
      {
        // mark that person is no longer visible
        link[i] = -1;
        gone[i] += 1;        // increments when link[i] < 0
        gcnt[i] = 0;         // not obviously staring at robot 
      }
    }
}


//= Adjusts viewed head position from DLL for current camera pose in world coords.
// returns gaze angle (always relative to camera optical axis, not world)

double jhcDudeDLL::world_coords (double& wx, double& wy, double& wz, int t) const
{
  double g, x, y, z;

  g  = dude_xyz(x, y, z, t);
  wx = x * cpan - y * span + cx;
  wy = x * span + y * cpan + cy;
  wz = z;                              // cz already added in by DLL
  return g;
}


//= Determine image pixel location for a real-world position wrt robot center.
// adjusts for camera position as well as pan and tilt 
// returns 1 if in front of camera, 0 if behind

int jhcDudeDLL::img_coords (double& ix, double &iy, double wx, double wy, double wz) const
{
  double dx, dy, dz, px, py, pz, tx, ty, tz;

  // shift to camera position
  dx = wx - cx;
  dy = wy - cy;
  dz = wz - cz;

  // undo camera pan
  px =  dx * cpan + dy * span;
  py = -dx * span + dy * cpan;
  pz =  dz;

  // undo camera tilt
  tx =  px;                            // right (+) or left (-) 
  ty =  py * ctilt + pz * stilt;       // distance from image plane
  tz = -py * stilt + pz * ctilt;       // up (+) or down (-)

  // perspective projection wrt image center
  ix = 0.5 * iw + flen * tx / ty;
  iy = 0.5 * ih + flen * tz / ty;
  return((ty > 0) ? 1 : 0);
}


//= Try associating new detections with old people (helps preserve names).
// works on missing people (not tracked on last cycle)

void jhcDudeDLL::revive_heads ()
{
  double wx, wy, wz, dx, dy, dz, d2, best, th = cozy * cozy;
  int i, t, iwin, twin;

  // consider each newly initiated head track
  for (t = 0; t < tmax; t++)
    if (dude_ok(t) == 0)
    {
      // get distance to all missing heads
      world_coords(wx, wy, wz, t);
      for (i = 0; i < pmax; i++)
        if (gone[i] > 0)
        {
          dx = wx - head[i][0];
          dy = wy - head[i][1];
          dz = wz - head[i][2];
          dist2[i][t] = dx * dx + dy * dy + dz * dz;      
        }
      }

  // greedily pair heads with people
  while (1)
  {
    // find next best match of a new head to a missing person
    twin = -1;
    for (t = 0; t < tmax; t++)
      if (dude_ok(t) == 0)
        for (i = 0; i < pmax; i++)
          if (gone[i] > 0)             // must be still missing             
            if ((d2 = dist2[i][t]) <= th)
              if ((twin < 0) || (d2 < best))
              {
                twin = t;
                iwin = i;
                best = d2;
              }

    // associate selected head with selected person 
    if (twin < 0)
      break;
    head[iwin][3] = world_coords(head[iwin][0], head[iwin][1], head[iwin][2], twin);
    if (fabs(head[iwin][3]) <= ptol)
      gcnt[iwin] = 1;                  // was zeroed when person vanished
    link[iwin] = twin;
    gone[iwin] = 0;                    // mark no longer missing
  }       
}


//= Create new entry for any person just detected.
// works on heads left over after considering all current people

void jhcDudeDLL::create_heads ()
{
  double g, wx, wy, wz; 
  int i, t;

  // look for newly initiated tracks (not detected or tracked)
  for (t = 0; t < tmax; t++)
    if (dude_ok(t) == 0)
    {
      // make sure head track not already linked
      for (i = 0; i < pmax; i++)
        if ((gone[i] >= 0) && (link[i] == t))
          break;
      if (i < pmax)
        continue;

      // create a new entry with some index
      g = world_coords(wx, wy, wz, t);
      if ((i = recycle_entry(wx * wx + wy * wy)) >= 0)
      {
        // record position wrt robot center
        head[i][0] = wx;
        head[i][1] = wy;
        head[i][2] = wz; 
        head[i][3] = g;

        // initialize status (id starts at 1)
        link[i] = t;
        gone[i] = 0;
        id[i] = ++last_id;   
        gcnt[i] = ((fabs(g) <= ptol) ? 1 : 0);          

        // initialize name
        name[i][0] = '\0';
        pend[i][0] = '\0';
        pcnt[i] = 0;
        ucnt[i] = 0;
      }
    }
}


//= Find best index to use for a newly detected person.
// returns -1 if new person at d2 = dist^2 farther than any other

int jhcDudeDLL::recycle_entry (double d2) const
{
  double wx, wy, dist2, away2 = d2;
  int i, miss = 0, win = -1;

  // look for inactive entry first
  for (i = 0; i < pmax; i++)
    if (gone[i] < 0)
      return i;

  // look for person missing the longest (all gone[] >= 0)
  for (i = 0; i < pmax; i++)
     if (gone[i] > miss)
     {
       miss = gone[i];
       win = i;
     }
  if (win >= 0)
    return win;

  // look for person farthest away (all gone[] == 0)
  for (i = 0; i < pmax; i++)
  {
    wx = head[i][0];
    wy = head[i][1];
    dist2 = wx * wx + wy * wy;
    if (dist2 > away2)
    {
      away2 = dist2;
      win = i;
    }
  }
  return win;      // could be -1 if new head is farthest
}


//= Erase entry for any person missing too long or too far away.
// also erase entry for people who should be visible but are not

void jhcDudeDLL::prune_heads ()
{
  double wx, wy, wz, ix, iy, rem2 = remote * remote;
  int i;
 
  // go through all active person entries
  for (i = 0; i < pmax; i++)
    if (gone[i] >= 0)
    {
      // check if not seen for too long
      if (gone[i] > forget)
      {
        rem_dude(i);
        continue;
      }

      // check if person is too far away from robot
      wx = head[i][0];
      wy = head[i][1];
      wz = head[i][2];
      if ((wx * wx + wy * wy) > rem2)
      {
        rem_dude(i);
        continue;
      }


      // see if tracked or likely not visible currently
      if ((gone[i] == 0) || (img_coords(ix, iy, wx, wy, wz) <= 0) ||
          (ix < 0.0) || (ix >= iw) || (iy < 0.0) || (iy >= ih))
        wait[i] = 0;
      else if (wait[i]++ >= vanish)    // check if too many detection failures
        rem_dude(i);
    }
}


//= Invalidate a particular person track (and clear any face reco pointers).

void jhcDudeDLL::rem_dude (int i)
{
  gone[i] = -1;
  if (spot == i)
    spot = -1;
  if (tweak == i)
    tweak = -1;
}


///////////////////////////////////////////////////////////////////////////
//                           Face Recognition                            //
///////////////////////////////////////////////////////////////////////////

//= Try to recognize face associated with some track to get name.
// harvests recognition result from processing initiated by query_track()
// person under investigation was stored in variable "focus"
// returns 1 if all action finished, 0 if waiting on recognition still
// Note: based on version from jhcFaceName class (with modifications)

int jhcDudeDLL::update_name ()
{
  const char *who;
  int reco;

  // nothing newly named or updates
  spot = -1;
  tweak = -1;

  // see if recognizer done with last face submitted (if any)
  // reco: 2 = sure, 1 = okay, 0 = poor or no match, -1 = nothing pending, -2 = still busy
  if (focus < 0)
    return 1;
  if ((reco = fr.Check()) <= -2)       // still processing
    return 0;
  if (reco <= 0)                       // no name to work with
    return 1;
  if (gone[focus] < 0)                 // person became invalid
    return 1;

  // harvest result and update consecutive count for same name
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
// returns index wrt person collection (not head tracks), -1 if nothing
// Note: based on version from jhcFaceName class (with modifications)

int jhcDudeDLL::choose_person () 
{
  double wx, wy, wz, d2, close;
  int i, best, win = -1;

  // find closest un-nmaed person with new (0) or detected (1) face 
  for (i = 0; i < pmax; i++)
    if ((gone[i] == 0) && (name[i][0] == '\0') && (dude_ok(link[i]) < 2))
    {
      world_coords(wx, wy, wz, link[i]);
      d2 = wx * wx + wy * wy;
      if ((win < 0) || (d2 < close))
      {
        win = i;
        close = d2;
      }
    }

  // otherwise find new (0) or detected (1) face with lowest pcnt
  if (win < 0)
    for (i = 0; i < pmax; i++)
      if ((gone[i] == 0) && (dude_ok(link[i]) < 2))
        if ((win < 0) || (pcnt[i] < best))
        {
          win = i;
          best = pcnt[i];
        }
  return win;
}


///////////////////////////////////////////////////////////////////////////
//                            Individual Info                            //
///////////////////////////////////////////////////////////////////////////

//= Determine person index for given unique ID number.

int jhcDudeDLL::Track (int id_val) const
{
  int i;

  for (i = 0; i < pmax; i++)
    if ((gone[i] >= 0) && (id[i] == id_val))
      return i;
  return -1;
}


//= Gives region of color image that should contain person's head.
// returns 1 if okay, 0 if person not currently visible or invalid
// Note: allows gathering of corresponding depth values to adjust position

int jhcDudeDLL::HeadBox (jhcRoi& box, int i) 
{
  int fx, fy, fw, fh;

  if ((i < 0) || (i >= pmax) || (gone[i] < 0) || (link[i] < 0))
    return 0;
  dude_face(fx, fy, fw, fh, link[i]);
  box.CenterRoi(fx, fy, fw, fh);
  return 1;
}


//= Gives world position of center of person's head wrt robot.
// returns 1 if okay, 0 if invalid

int jhcDudeDLL::HeadXYZ (jhcMatrix& full, int i) const
{
  if ((i < 0) || (i >= pmax) || (gone[i] < 0))
    return 0;
  full.SetVec3(head[i][0], head[i][1], head[i][2]);
  return 1;
}


//= Force the location of some person's head to be at given world position.

void jhcDudeDLL::SetXYZ (int i, jhcMatrix& pos)
{
  if ((i < 0) || (i >= pmax) || (gone[i] < 0))
    return;
  head[i][0] = pos.X();
  head[i][1] = pos.Y();
  head[i][2] = pos.Z();
}


///////////////////////////////////////////////////////////////////////////
//                              Eye Contact                              //
///////////////////////////////////////////////////////////////////////////

//= Tells whether any person is currently looking at the robot's camera.

int jhcDudeDLL::AnyGaze () const
{
  int i;

  for (i = 0; i < pmax; i++)
    if ((gone[i] == 0) && (gcnt[i] > 0))
      return 1;
  return 0;
}


//= Find person who most recently started looking at the robot's camera.
// returns -1 if no one is currently staring

int jhcDudeDLL::GazeNew () const
{
  int i, cycles, win = -1;

  for (i = 0; i < pmax; i++)
    if ((gone[i] == 0) && (gcnt[i] > 0))
      if ((win < 0) || (gone[i] < cycles))
      {
        win = i;
        cycles = gcnt[i];
      }
  return win;
}


//= Preferred robot gaze is toward person closest to center of color image.
// returns false if none, else binds full 3D head coordinates (in inches)

bool jhcDudeDLL::Interest (jhcMatrix& xyz, int iw, int ih) 
{
  double wx, wy, wz;
  int midx = iw >> 1, midy = ih >> 1, win = -1;
  int i, fx, fy, fw, fh, dx, dy, d2, best;

  // find person with head closest to middle of image
  for (i = 0; i < pmax; i++)
    if (gone[i] == 0)
    {
      dude_face(fx, fy, fw, fh, link[i]);
      dx = fx - midx;
      dy = fy - midy;
      d2 = dx * dx + dy * dy;
      if ((win < 0) || (d2 < best))
      {
        win = i;
        best = d2;
      }
    }

  // return 3D location of best head
  if (win < 0)
    return false;
  dude_xyz(wx, wy, wz, win);
  xyz.SetVec3(wx, wy, wz);
  return true;
}


///////////////////////////////////////////////////////////////////////////
//                           Debugging Graphics                          //
///////////////////////////////////////////////////////////////////////////

//= Show labelled boxes around person heads in frontal (color image) view.
// color: magenta = tracked, cyan = detected, yellow = newest staring, green = speaker
// each head labelled with person first name (if known) else with unique ID
// Note: does not need overhead map since this is a frontal view (color camera)

void jhcDudeDLL::DudeView (jhcImg& dest, int talk) 
{
  jhcRoi box;
  char tag[80];
  char *end;
  int i, col, fx, fy, fw, fh, ej, gz = GazeNew();

  // find all currently visible people
  for (i = 0; i < pmax; i++)
    if (gone[i] == 0)
    {
      // pick person color
      if (id[i] == talk)               // speaker (green)
        col = 2;
      else if (i == gz)                // staring (yellow)
        col = 3;
      else if (dude_ok(link[i]) < 2)   // face detected (cyan)
        col = 6;
      else                             // just tracked (magenta)
        col = 5;

      // box thickness
      ej = (((id[i] == talk) || (i == gz)) ? 3 : 1);

      // determine label to use
      if (name[i][0] != '\0')
      {
        strcpy_s(tag, name[i]);
        if ((end = strchr(tag, ' ')) != NULL)    // just first name
          *end = '\0';
      }
      else
        sprintf_s(tag, "%d", id[i]);             // id number only

      // draw face box with label near it
      dude_face(fx, fy, fw, fh, link[i]);
      box.CenterRoi(fx, fy, fw, fh);
      RectEmpty(dest, box, ej, -col);
      LabelBox(dest, box, tag, -16, -col);
    }
}


//= Show labelled boxes around person heads in overhead map view.
// each head labelled with person first name (if known) else with unique ID

void jhcDudeDLL::DudeMap (jhcImg& dest, const jhcAreaMap *ohd, int talk) 
{
  // make sure overhead map exists
  if (ohd == NULL)
    return;

  // local variables
  jhcRoi box;
  char tag[80];
  char *end;
  double x0 = ohd->MX0(), y0 = ohd->MY0(), ppi = ohd->PPI();
  double ix, iy, hsz = 8.0 * ppi;                // 8" box
  int i, col;

  // find all currently visible people
  dest.Clone(ohd->Map());
  for (i = 0; i < pmax; i++)
    if (gone[i] == 0)
    {
      // pick person color and label to use
      col = ((id[i] == talk) ? 6 : 5);           // cyan or magenta
      if (name[i][0] != '\0')
      {
        strcpy_s(tag, name[i]);
        if ((end = strchr(tag, ' ')) != NULL)    // just first name
          *end = '\0';
      }
      else
        sprintf_s(tag, "%d", id[i]);             // id number only

      // draw face box with label near it
      ix = ppi * (x0 + head[i][0]);
      iy = ppi * (y0 + head[i][1]);
      box.SetCenter(ix, iy, hsz, hsz);
      RectEmpty(dest, box, 3, -col);
      LabelBox(dest, box, tag, -16, -col);
    }
}


//= Show overhead map of heads and gaze directions.

void jhcDudeDLL::GazeMap (jhcImg& dest, const jhcAreaMap *ohd)
{
  // make sure overhead map exists
  if (ohd == NULL)
    return;

  // local variables
  double w = 11.0, d = 3.0, len = 240.0;           
  double x0 = ohd->MX0(), y0 = ohd->MY0(), ppi = ohd->PPI();
  double hx, hy, rx, ry, hrads, rrads,  hw = ppi * 0.5 * w;
  double x = ppi * (cx + x0), y = ppi * (cy + y0);
  int i, col;

  // show all heads plus camera mark
  DudeMap(dest, ohd);
  DrawLine(dest, x, y, x - ppi * d * cpan, y - ppi * d * span, 1, -5);
  DrawLine(dest, x - hw * span, y + hw * cpan, x + hw * span, y - hw * cpan, 1, -5);

  // find all currently detected faces (= valid gaze)
  for (i = 0; i < pmax; i++)
    if ((gone[i] == 0) && (link[i] >= 0))
    {
      // head center in image
      hx = x0 + ppi * head[i][0];
      hy = y0 + ppi * head[i][1];
      hrads = atan2(cy - hy, cx - hx);

      // end of gaze ray in image
      rrads = hrads + D2R * head[i][2];
      rx = hx + len * cos(rrads);
      ry = hy + len * sin(rrads);

      // draw a heavy green line for pan (yellow when staring)
      col = ((gcnt[i] > 0) ? -3 : -2);
      DrawLine(dest, hx, hy, rx, ry, 3, col);
    }
}


//= Show potential person chest regions in overhead map view. 
// fakes bodies as gaze-oriented rectangles (cyan)

void jhcDudeDLL::ChestMap (jhcImg& dest, const jhcAreaMap *ohd) const
{
  // make sure overhead map exists
  if (ohd == NULL)
    return;

  // local variables
  double hx, hy, wid = 16.0, ht = 9.0, rnd = 6.7;
  double x0 = ohd->MX0(), y0 = ohd->MY0(), ppi = ohd->PPI();
  int i;

  // go through all currently seen people
  dest.Clone(ohd->Map());
  for (i = 0; i < pmax; i++)
    if (gone[i] == 0)
    {
      hx = x0 + ppi * head[i][0];
      hy = y0 + ppi * head[i][1];
      if (head[i][3] < 180.0)
        BlockRot(dest, hx, hy, ppi * wid, ppi * ht, head[i][3], -6);     
      else
        CircleFill(dest, hx, hy, ppi * rnd, -6);
    }
}


//= Show person head and shoulders in overhead map view.
// fakes heads as circles (green) and shoulders as gaze-oriented ellipses (blue)

void jhcDudeDLL::OmegaMap (jhcImg& dest, const jhcAreaMap *ohd) 
{
  // make sure overhead map exists
  if (ohd == NULL)
    return;

  // local variables
  double hx, hy, x0 = ohd->MX0(), y0 = ohd->MY0(), ppi = ohd->PPI();
  double sz = ppi * 8.0, sz2 = 0.5 * sz, wid = 18.0, ht = 10.0, rnd = 6.7;
  int i;

  // go through all currently seen people
  // empty overhead depth map
  dest.SetSize(ohd->MapW(), ohd->MapH(), 1);
  dest.FillArr(0);

  // find all currently visible people
  for (i = 0; i < pmax; i++)
    if (gone[i] == 0)
    {
      hx = x0 + ppi * head[i][0];
      hy = y0 + ppi * head[i][1];
      if (head[i][3] < 180.0)
        EllipseEmpty(dest, hx, hy, ppi * wid, ppi * ht, head[i][3], 3, -4);    // blue
      else
        CircleEmpty(dest, hx, hy, ppi * rnd, 3, -4); 
      CircleFill(dest, hx, hy, sz2, -2);                                       // green
      RectEmpty(dest, hx - sz2, hy - sz2, sz, sz, 1, -7);                      // white 
    }
}
