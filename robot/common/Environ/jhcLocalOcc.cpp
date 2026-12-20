// jhcLocalOcc.cpp : builds and maintains local occupancy map around robot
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

#include "Interface/jhcMessage.h"      // common video
#include "Interface/jms_x.h"
#include "Interface/jtimer.h"          // for profiling

#include "Environ/jhcLocalOcc.h"


///////////////////////////////////////////////////////////////////////////
//                      Creation and Initialization                      //
///////////////////////////////////////////////////////////////////////////

//= Default destructor does necessary cleanup.

jhcLocalOcc::~jhcLocalOcc ()
{
}


//= Default constructor initializes certain values.

jhcLocalOcc::jhcLocalOcc ()
{
  strcpy_s(name, "occ");
  SetFit(4.0, 10000, 2.0, 3.0, 4.0, 2.0, 100);             
  Defaults();
  Reset();
  dbg = 0;
}


///////////////////////////////////////////////////////////////////////////
//                         Processing Parameters                         //
///////////////////////////////////////////////////////////////////////////

//= Parameters used for ground obstacle map.
// ipp, zhi, and zlo are member variables of base class jhcOverhead3D

int jhcLocalOcc::env_params (const char *fname)
{
  jhcParam *ps = &eps;
  int ok;

  ps->SetTag("occ_env", 0);
  ps->NextSpecF( &dej,    96.0, "Distance to map edge (in)");     // 8 ft
  ps->NextSpecF( &ipp,     0.3, "XY resolution (in)");
  ps->NextSpecF( &hat,     4.0, "Max height over camera (in)");
  ps->NextSpecF( &zhi,     4.0, "Wall start height (in)");      
  ps->NextSpecF( &zlo,    -4.0, "Sensing below surface (in)");
  ps->NextSpecF( &fbump,   2.5, "Max floor deviation (in)");

  ps->NextSpec4( &thin,    0,   "Thin object filter scale (pel)");
  ps->NextSpec4( &drop,  100,   "Object area to ignore (pel)");
  ok = ps->LoadDefs(fname);
  ps->RevertAll();
  return ok;
}


//= Parameters used for robot size and map confidence fading.

int jhcLocalOcc::geom_params (const char *fname)
{
  jhcParam *ps = &gps;
  int ok;

  ps->SetTag("occ_geom", 0);
  ps->NextSpecF( &rside,   8.0, "Robot half width (in)");
  ps->NextSpecF( &rfwd,   14.0, "Fwd robot protrusion (in)");   // was 14 then 15
  ps->NextSpecF( &rback,  14.0, "Rear robot extension (in)");
  ps->NextSpecF( &pad,     1.5, "Body footprint margin (in)");
  ps->NextSpecF( &chute,   1.0, "Path side clearance (in)");
  ps->NextSpec4( &hole,  500,   "Floor hole to ignore (pel)");

  ps->NextSpecF( &fade,   30.0, "Confidence decay (sec)");
  ps->NextSpecF( &temp,    5.0, "Moving obj decay (sec)");
  ok = ps->LoadDefs(fname);
  ps->RevertAll();
  return ok;
}


//= Parameters used for synthetic sensors and obstacle avoidance.

int jhcLocalOcc::nav_params (const char *fname)
{
  jhcParam *ps = &nps;
  int ok;

  ps->SetTag("occ_nav", 0);
  ps->NextSpecF( &veer,   15.0, "Sensor spacing (deg)");
  ps->NextSpecF( &lead,   18.0, "Max path length (in)");
  ps->NextSpec4( &free,    1,   "Allow all turn angles");
  ps->NextSpecF( &wmat,   36.0, "Doormat width (in)");
  ps->NextSpecF( &hmat,   24.0, "Doormat height (in)");
  ps->NextSpecF( &tmat,    5.0, "Known valid left (sec)");

  ps->NextSpecF( &glide,  12.0, "Min good path (in)");
  ps->NextSpecF( &orient, 60.0, "Max turn for move (deg)");
  ok = ps->LoadDefs(fname);
  ps->RevertAll();
  return ok;
}


///////////////////////////////////////////////////////////////////////////
//                           Parameter Bundles                           //
///////////////////////////////////////////////////////////////////////////

//= Read all relevant defaults variable values from a file.

int jhcLocalOcc::Defaults (const char *fname)
{
  int ok = 1;

  ok &= env_params(fname);
  ok &= plane_params(fname);
  ok &= geom_params(fname);
  ok &= nav_params(fname);
  ok &= beam_params(fname);            // from jhcOverhead3D
  return ok;
}


//= Write current processing variable values to a file.

int jhcLocalOcc::SaveVals (const char *fname) const
{
  int ok = 1;

  ok &= eps.SaveVals(fname);
  ok &= pps.SaveVals(fname);
  ok &= gps.SaveVals(fname);
  ok &= nps.SaveVals(fname);
  ok &= kps.SaveVals(fname);           // from jhcOverhead3D
  return ok;
}


///////////////////////////////////////////////////////////////////////////
//                           Synthetic Sensors                           //
///////////////////////////////////////////////////////////////////////////

//= Determine if front few paths have very little safe travel.

bool jhcLocalOcc::Tight (double hem) const
{
  double half = 20.0;                            // looks at +/- 20 degs (approx)
  int di, rng = ROUND(ndir * half / 180.0); 

  for (di = -rng; di <= rng; di++)
    if (dist[ndir + di] >= hem)
      return false;
  return true;
//  return((dist[ndir - 1] < hem) && (dist[ndir] < hem) && (dist[ndir + 1] < hem));
}


///////////////////////////////////////////////////////////////////////////
//                              Main Functions                           //
///////////////////////////////////////////////////////////////////////////

//= Reset state for the beginning of a sequence.

void jhcLocalOcc::Reset ()
{
  double bw, diag = 1.0;     // was 1.4142 for obst image diagonal
  int sdim, cm, ct;

  // instantaneous "map" projection (all values in inches)
  mh = diag * dej;
  bw = mh * (InputW() / kf);
  mw = __min(bw, 2.0 * mh);
  x0 = 0.5 * mw;
  y0 = 0.0;                  // for beam-only projection
  ztab0 = 0.0;
  jhcOverhead3D::Reset();              

  // images just covering field of view of sensor (no pan)
  dev.SetSize(map);
  block.SetSize(map);
  beam.SetSize(map);

  // set up full-sized overhead terrain layout images
  sdim = ROUND(2.0 * map.YDim() / diag);
  scan.SetSize(sdim, sdim);
  sea.SetSize(scan);
  clr.SetSize(scan);
  obst.InitSize(scan);       // all zero
  conf.InitSize(scan);       // all zero
  
  // confidence timing and pixel values
  rate = 30.0;
  cwait = ROUND(rate * fade / 255.0);
  cm = ROUND(rate * fade / cwait);
  ct = ROUND(rate * temp / cwait);
  cmax = BOUND(cm);
  ctmp = BOUND(ct);
  ccnt = 0;

  // robot position and orientation and travel history
  rx = 0.0;
  ry = 0.0;
  raim = 0.0;
  nh = 0;
  fill = 0;
  minit = 0;

  // oriented local maps and navigation
  set_spin(veer);
  stuck = 0;
  side = 0;
}


//= Make up a bunch of local maps for various robot orientations.

void jhcLocalOcc::set_spin (double da)
{
  double s = rside + pad, f = __max(rfwd, rback) + lead + pad;
  int i, nd, sz = ROUND(2.0 * sqrt(s * s + f * f) / ipp) + 3;
 
  // figure out number of orientations and pixel size
  nd = ROUND(180.0 / da) & 0xFE;
  nd = __min(nd, 18);
  if ((nd == ndir) && (sz == spin[0].XDim()))
    return;

  // make individual direction travel maps (only for ELI-model robots)
  if (thin <= 0)
    for (i = 0; i < nd; i++)
      spin[i].SetSize(sz, sz, 1);      // for block-shifting path estimation
  ndir = nd;
}


//= Get ready to accept new depth data after robot moves.
// "fwd" and "lf" are base motion in previous direction, then "dr" rotation 
// allows robot travel in fractional pixels without blurring map
// takes around 0.9ms (max 1.5ms) at 2.7GHz when moving

void jhcLocalOcc::AdjustMaps (double fwd, double lf, double dr)
{
  double rads = D2R * (raim + 90.0), c = cos(rads), s = sin(rads);
  int shx, shy;

  // decay confidence in map pixels
  if (++ccnt >= cwait)                    
  {
    jhcLUT::Offset(conf, conf, -1); 
    OverGate(obst, obst, conf);        // erase if conf = 0   
    ccnt = 0;
  }

  // figure out new robot position (inches and degrees)
  adj_hist(fwd, lf, dr);
  rx += c * fwd - s * lf; 
  ry += s * fwd + c * lf;
  raim += dr;

  // see if map needs integral shift
  shx = (int)(-rx / ipp);
  shy = (int)(-ry / ipp);
  if ((shx == 0) && (shy == 0))
    return;

  // move maps and adjust robot position
  Shift(obst, shx, shy);
  Shift(conf, shx, shy);
  rx += ipp * shx;
  ry += ipp * shy;
}


//= Move robot position history points to account for new position.
// "fwd" and "lf" are base motion in previous direction, then "dr" rotation 
// maintains trajectory relative to robot (primarily for Tail() function)

void jhcLocalOcc::adj_hist (double fwd, double lf, double dr)
{
  double x, y, rads = -D2R * dr, c = cos(rads), s = sin(rads);
  int i, j;

  // add current robot location
  xhist[fill] = 0.0;
  yhist[fill] = 0.0;

  // move all old locations
  for (i = 1; i < nh; i++)
  {
    j = ((fill + tail) - i) % tail;    // modulo neg is neg!
    x = xhist[j] - lf;
    y = yhist[j] - fwd;
    xhist[j] = x * c - y * s;
    yhist[j] = x * s + y * c;
  }

  // increment count and rotate circular array
  nh = __min(nh + 1, tail);
  fill = (fill + 1) % tail;
}
 

//= See what fraction of pixels in front of robot are relatively fresh.
// variant of jhcResize::Rigid without source pixel check or scaling
// typically called by ComputePaths()

void jhcLocalOcc::known_ahead (double& any, const jhcImg& cf) const
{
  double cx = 0.5 * wmat, cy = 0.5 * hmat, off = rfwd + cy;
  double rads = -D2R * raim, c = cos(rads), s = sin(rads);
  double px = ipp * cf.XMidF() + rx + off * s, py = ipp * cf.YMidF() + ry + off * c; 
  int x, isx, isx0 = ROUND(65536.0 * (px - cx * c - cy * s) / ipp), is = ROUND(65536.0 * s);
  int y, isy, isy0 = ROUND(65536.0 * (py + cx * s - cy * c) / ipp), ic = ROUND(65536.0 * c);
  int v, th = ROUND(rate * tmat / cwait), w = ROUND(wmat / ipp), h = ROUND(hmat / ipp), cnt = 0;

  // find closest source pixel and check against threshold
  for (y = h; y > 0; y--, isx0 += is, isy0 += ic)
  {
    isx = isx0;
    isy = isy0;
    for (x = w; x > 0; x--, isx += ic, isy -= is)
    {
      v = cf.ARef((isx + 32768) >> 16, (isy + 32768) >> 16);
      if (v >= th)
        cnt++;
    }
  }
  any = cnt / (double)(w * h);
}


///////////////////////////////////////////////////////////////////////////
//                      Map Building and Sensors                         //
///////////////////////////////////////////////////////////////////////////

//= Analyze depth image into free-space and obstacles then combine with overall map.
// "obst" pixels: 255 tall obstacle
//                128 non-floor area
//                 50 traversable floor
//                  0 unknown
// also maintains per-pixel recency in "conf" to help erase old parts of map
// tries to speed up computation by only using region where overhead projection is valid

void jhcLocalOcc::RefineMaps (const jhcImg& d16, const jhcMatrix& pos, const jhcMatrix& dir) 
{
  double rx0, ry0, rads = D2R * raim, c = cos(rads), s = sin(rads);
  int gap = 10;              // probably should be a menu parameter

  // backwards compatibility for ELI-model robots
  if (thin <= 0)
  {
    RefineMaps2(d16, pos, dir);
    return;
  }

jtimer(30, "Reproject");  
  // get sparse heights above floor along sensor direction
  // camera at middle bottom of image (ignore pan for now)
  SetCam(0, 0.0, 0.0, pos.Z(), 90.0, dir.T(), dir.R(), 1.5 * dej);
  minit = 1;
  Reproject(map, d16, 0, 0, pos.Z() + hat, 1);

  // densify (approximate) and find deviations from planar floor fit
  StreakUp(dev, map, gap);
  NZBoxAvg(dev, dev, 3);               
  PlaneDev(dev, dev, fbump, 2.0 * fbump);
jtimer_x(30);

jtimer(31, "find obstructions");  // 7 ms
  // get local scan image of floor, bad areas, and hi/lo heights
  scan.FillMax(0);
  if (!NoPlane())
  {
    // find obstructions
    Between(block, dev, 178, 78, 255, 1);        // bad plane fit areas
    if (thin > 1)
      BoxThresh(block, block, thin, 180);        // ditch skinny and small
    if (drop > 0)
      RemSmall(block, block, 0.0, drop);

    // combine floor with obstructions
    Between(beam, dev, 78, 178);                 // blue floor
    BoxThresh(beam, beam, 3, 80, 50);
    UnderGate(beam, beam, block, 128, 128);      // green non-floor
  }

  // add white walls (very tall things)
  MarkTween(beam, map, 255, 255);

  // convert sensor beam image to oriented full-sized overhead view
  // insertion center is camera position rotated by robot heading
  rx0 = (c * pos.X() - s * pos.Y() + rx) / ipp + scan.XMidF();
  ry0 = (s * pos.X() + c * pos.Y() + ry) / ipp + scan.YMidF();
  SampleNZ(scan, rx0, ry0, beam, beam.XMidF(), 0.0, raim + dir.P() - 90.0, 1);  

  // add blue body footprint then update full-sized obst and conf images
  RefreshBody(&scan);
  scan.MaxRoi();                                  
jtimer_x(31);                       
}


//= Area currently covered by robot chassis is always de facto clear.
// Note: for use with non-normalized maps (raim makes a difference)

void jhcLocalOcc::RefreshBody (const jhcRoi *chg)
{
  jhcRoi area;
  double rads = D2R * (raim + 90.0), shift = 0.5 * (rfwd - rback);
  double cx = scan.XMidF() + (rx + shift * cos(rads)) / ipp;
  double cy = scan.YMidF() + (ry + shift * sin(rads)) / ipp; 
  double len = (rfwd + rback + 2.0 * pad) / ipp, wid = 2.0 * (rside + pad) / ipp; 

  // backwards compatibility for ELI-model robots
  if (thin <= 0)
    return;

  // see if local scan was analyzed 
  if (chg != NULL)
    area.CopyRoi(*chg);      // save since chg is often "scan"
  else
    scan.FillMax(0);         // no sensor-based changes to obst
     
  // draw rectangle at current heading angle (sets tight ROI)
  BlockRot(scan, cx, cy, len, wid, raim + 90.0, 50, 0, 0, 1);  
  if (chg != NULL)
    scan.AbsorbRoi(area);    // change region now includes body

  // combine with old map and update confidence
  OverlayNZ(obst, scan);
  UnderGate(conf, conf, scan, 1, cmax);
  obst.MaxRoi();
  conf.MaxRoi();
}


//= Use consolidated map of free-space and obstacles to generate distance pseudo-sensors.
// "dist[]" array has amount that can be moved forward and back at various angles

void jhcLocalOcc::ComputePaths () 
{
  jhcRoi fill;
  double ang, step = 180.0 / ndir;
  int dev, sc = (ROUND(2.0 * (rside + chute) / ipp) + 1) | 0x01;  

  // backwards compatibility for ELI-model robots
  if (thin <= 0)
  {
    ComputePaths2();
    return;
  }
 
jtimer(33, "ComputePaths");  // 47 ms!
  // only look at filled portions of map (for efficiency)
  if (RegionNZ(fill, obst) <= 0)
    return;
  obst.CopyRoi(fill);
  obst.GrowRoi(1, 1);
  if (obst.RoiMinDim() < sc)           // should never happen (pad > chute)
    return;

jtimer(40, "FillHoles");
  // remove small non-obstacle holes in floor (clr = open areas)
  clr.FillMax(0);
  MatchKey(clr, obst, 50);
  FillHoles(clr, clr, hole);           
  UnderGate(clr, clr, obst, 100);
jtimer_x(40);

jtimer(41, "Sea morphology");
  // shrink then expand floor by robot width (sea = traversable)
  sea.FillMax(0);
  Complement(sea, clr);
  BoxThresh(sea, sea, sc, 1, 0, 255);  
  BoxThresh(sea, sea, sc, 1);
  OverGate(sea, sea, clr); 
jtimer_x(41);

  // determine where front of robot can go in traversal basin 
  ang = raim - 90.0;
  for (dev = -ndir; dev < ndir; dev++, ang += step)
    dist[ndir + dev] = traverse(sea, ang);
  rt0 = -ndir;                                   // all are valid
  lf1 = ndir - 1;

  // check doormat and restore ROIs (partly for display)
  known_ahead(known, conf);               
  obst.MaxRoi();
  clr.MaxRoi();                       
  sea.MaxRoi();            
jtimer_x(33);
}  


//= Draw ray from robot center stopping at first non-floor pixel.
// returns length (in inches) of full traversable ray from robot center

double jhcLocalOcc::traverse (const jhcImg& basin, double ang) const
{
  double rx = basin.XMidF(), ry = basin.YMidF();
  double rads = D2R * ang, c = cos(rads), s = sin(rads);   
  double dx, dy, x, y, len, side = rside / ipp, norm = ang;

  // get ray angle in range -180 to + 180 degrees
  while (norm <= -180.0)
    norm += 360.0;
  while (norm > 180.0)
    norm -= 360.0;

  // step along Y if close to vertical
  if ((fabs(norm) >= 45.0) && (fabs(norm) <= 135.0))
  {
    dy = ((norm > 0.0) ? 1.0 : -1.0);
    dx = dy * c / s;
  }
  else
  { 
    dx = ((fabs(norm) < 90.0) ? 1.0 : -1.0);
    dy = dx * s / c;
  }
   
  // extend ray as long as still in basin
  x = rx + side * c;
  y = ry + side * s;
  while (basin.ARef(ROUND(x), ROUND(y)) != 0)
  {
    x += dx;
    y += dy;
  }

  // compute physical length and potential robot motion
  dx = x - rx;
  dy = y - ry;
  len = ipp * sqrt(dx * dx + dy * dy) - (rfwd + chute);
  return __max(0.0, len);
}


///////////////////////////////////////////////////////////////////////////
//                  Fancier Map Building and Sensors                     //
///////////////////////////////////////////////////////////////////////////

//= Update floor map based on depth image taken by camera with given pose.
// "d16" is frontal depth map from Kinect, should call SetOptics if using Kinect2
// "pos" is camera position wrt map origin (y forward, x to right, z up)
// "dir" is camera angles in form of: (pan tilt roll) not pointing vector
// floor is within "fbump" of fitted plane and is generally traversable area 
// walls are map >= "zhi" (up to "hat" over camera) and define shape of environment
// other non-zero map areas are likely obstacles (permanent or temporary)
// should skip if camera is slewing rapidly (esp. tilt) like during a saccade
// takes about 8.9ms at 2.7GHz - need to call ComputePaths
// Note: original version for ELI-model robots 

void jhcLocalOcc::RefineMaps2 (const jhcImg& d16, const jhcMatrix& pos, const jhcMatrix& dir) 
{
  jhcMatrix p2(4), d2(4);

  // convert camera position using current map orientation 
  p2.RotPan3(pos, raim);
  p2.IncVec3(rx, ry, 0.0);
  d2.RelVec3(dir, raim, 0.0, 0.0);
  SetCam(0, p2, d2, 1.2 * dej);

  // get actual heights above surface and mark missing floor area
  map.FillArr(0);
  BeamFill(map, ztab, 1);
  Reproject(map, d16, 0, 0, pos.Z() + hat, 0);

  // find deviations from planar floor fit to get obstructions
  PlaneDev(dev, map, fbump, 2.0 * fbump);
  if (NoPlane())
  {
    LimitMax(dev, map, 2);                       // valid depth as below floor
    Threshold(block, map, 254);                  // only very tall stuff blocks
  }
  else
  {
    MarkTween(dev, map, 1, 1, 1);                // missing depth cannot fit     
    BandGate(block, map, dev, 178, 78);          // all non-floor items block
  }
  RemSmall(block, block, 0.0, drop);                   
  
  // do basic combination of new scan with existing map 
  mixin_scan(obst, conf, block, dev);
}


//= Add non-floor things as permanent obstacles to unknown areas, else mark as temporary.
// <pre>
//                         OLD
//           | obst  temp  miss  flr  none
//    NEW    | 255   200   128    50     0
//  ---------+-----------------------------
//  obst 255 | 255   200   255   200   255
//  miss 128 | 255   200   128    50   128
//  flr   50 |  50    50    50    50    50 
//  none   0 | 255   200   128    50     0
//
// </pre>
// if new flr  -> flr
// if new miss -> miss if miss or none
// if new obst -> temp if temp or floor, else obst

void jhcLocalOcc::mixin_scan (jhcImg& obs, jhcImg& cf, const jhcImg& junk, const jhcImg& flat) const
{
  int x, y, rw = junk.RoiW(), rh = junk.RoiH(), sk = obs.RoiSkip(junk);
  const UC8 *j = junk.RoiSrc(), *f = flat.RoiSrc();
  UC8 *m = obs.RoiDest(junk), *c = cf.RoiDest(junk);

  for (y = rh; y > 0; y--, m += sk, c += sk, j += sk, f += sk)
    for (x = rw; x > 0; x--, m++, c++, j++, f++)
      if ((*f >= 78) && (*f <= 178))               // NEW FLOOR (overrides all)
      {
        *m = 50;                                   // blue = floor 
        *c = cmax;
      }
      else if (*f == 1)                            // NEW MISS (weakest feature)
      {
        if ((*c == 0) || (*m <= 1))
        {
          *m = 128;                                // green = missing 
          *c = cmax;
        }
      }
      else if (*j > 0)                             // NEW OBST (temp or fixed)
      {
        if ((*c > 0) && ((*m == 50) || (*m == 200)))
        {
          *m = 200;                                // red = temporary 
          *c = __min(*c, ctmp);                    // fades fast after first found
        }
        else
        {
          *m = 255;                                // white = fixed 
          *c = cmax;
        }
      }
      else if (*f > 1)
        *c = cmax;                                 // floor fitting failed
}


//= Find allowable travel distances at various orientations.
// Note: original version for ELI-model robots

void jhcLocalOcc::ComputePaths2 ()
{
  // clean up new version of map
  block_bot(obst, conf);
  RemSmall(clr, obst, 0.0, drop, 100);      
  erase_blips(obst, clr);

  // analyze travel directions and check doormat
  build_spin(obst);
  known_ahead(known, conf);
}


//= Set area corresponding to robot (with padding) to be floor in rotated map.
// needs 1 pixel extra padding all around to guarantee clr_paths succeeds 
// altered to guarantee robot can always "wiggle" a little bit

void jhcLocalOcc::block_bot (jhcImg& obs, jhcImg& cf) const
{
  double len = (rfwd + rback + 2.0 * pad) / ipp + 2.0, wid = 2.0 * (rside + pad) / ipp + 2.0; 
  double rx0 = obs.XMidF() + rx  / ipp, ry0 = obst.YMidF() + ry / ipp;
  double dev, ang, rads, cx, cy, off = 0.5 * (rfwd - rback) / ipp, step = 180.0 / ndir;

  for (dev = -step; dev <= step; dev += step)
  {
    ang = dev + raim + 90.0;
    rads = D2R * ang;
    cx = rx0 + off * cos(rads);
    cy = ry0 + off * sin(rads);
    BlockRot(obs, cx, cy, len, wid, ang, 50);
    BlockRot( cf, cx, cy, len, wid, ang, cmax);
  }
}


//= Get rid of small problems in combined map.

void jhcLocalOcc::erase_blips (jhcImg& obs, const jhcImg& junk) const
{
  int x, y, rw = junk.RoiW(), rh = junk.RoiH(), sk = obs.RoiSkip(junk);
  const UC8 *j = junk.RoiSrc();
  UC8 *m = obs.RoiDest(junk);

  for (y = rh; y > 0; y--, m += sk, j += sk)
    for (x = rw; x > 0; x--, m++, j++)
      if ((*m > 100) && (*j < 255))
        *m = 0;
}


//= Fill in forward and backward drivable distances at various angles.
// assumes motion is turning in place by some angle followed by driving straight
// <pre>
// given ndir = 12 (hnd = 6):
//
// spin images
//   abs =  0                      hnd                     ndir
//   dev = -hnd                     0                      +hnd
//   idx =  0   1   2   3   4   5   6   7   8   9  10  11  (12)
//   ang = -90 -75 -60 -45 -30 -15  0  15  30  45  60  75
//
// dist readings
//   abs =   0                           hnd                     ndir                  ndir+hnd                 2*ndir
//   dev = -ndir                        -hnd    (rt0)         -1   0  +1     (lf1)       +hnd                    +ndir
//   idx =   0    1    2    3    4    5   6   7   8   9   10  11  12  13  14  15  16  17  18  19  20  21  22  23  (24)
//   ang = -180 -165 -150 -135 -120 -105 -90 -75 -60 -45 -30 -15   0  15  30  45  60  75  90 105 120 135 150 165
//   src =   B6   B7   B8   B9  B10  B11  F0  F1  F2  F3  F4  F5  F6  F7  F8  F9 F10 F11  B0  B1  B2  B3  B4  B5  
//
// </pre>
// takes about 1.6ms for 15 deg spacing with 18" lookahead @ 0.3" resolution

void jhcLocalOcc::build_spin (const jhcImg& env) 
{
  double ang, step = 180.0 / ndir;
  int i, dev, hnd = ndir / 2, nd2 = 2 * ndir;

  // rotate local portion of map and measure robot free path length
  ang = raim - hnd * step;
  for (dev = -hnd; dev < hnd; dev++, ang += step)
  {
    rigid_samp(spin[hnd + dev], env, -ang);
    clr_paths(dist[ndir + dev], dist[(nd2 + dev) % nd2], spin[hnd + dev]);
  }
  dist[ndir] = __max(0.0, dist[ndir]);
  dist[0]    = __max(0.0, dist[0]);

  // possibly allow all turn angles (even if robot is in tight passage) 
  if (free > 0)
  {
    for (i = 0; i < nd2; i++)
      dist[i] = __max(0.0, dist[i]);
    rt0 = -ndir;
    lf1 = ndir - 1;
    return;
  }

  // find range of reachable orientations (deviations rt0 to lf1 are okay)
  for (rt0 = -1; rt0 >= -ndir; rt0--)
    if ((dist[ndir + rt0] < 0.0) || (dist[nd2 + rt0] < 0.0))
      break;
  rt0++;
  for (lf1 = 1; lf1 < ndir; lf1++)
    if ((dist[ndir + lf1] < 0.0) || (dist[lf1] < 0.0))
       break;
  lf1--;
}


//= Sample main map into smaller map after recentering and rotating.
// variant of jhcResize::Rigid without source pixel check or scaling

void jhcLocalOcc::rigid_samp (jhcImg& dest, const jhcImg& src, double degs) const
{
  double cx = dest.XMidF(), cy = dest.YMidF();
  double rads = D2R * degs, c = cos(rads), s = sin(rads);
  double rx0 = src.XMidF() + rx / ipp, ry0 = src.YMidF() + ry / ipp;
  int isx, isx0 = ROUND(65536.0 * (rx0 - cx * c - cy * s)), is = ROUND(65536.0 * s);
  int isy, isy0 = ROUND(65536.0 * (ry0 + cx * s - cy * c)), ic = ROUND(65536.0 * c);
  int x, y, w = dest.XDim(), h = dest.YDim(), dln = dest.Line();
  UC8 *d, *d0 = dest.PxlDest();

  for (y = h; y > 0; y--, d0 += dln, isx0 += is, isy0 += ic)
  {
    isx = isx0;
    isy = isy0;
    d = d0;
    for (x = w; x > 0; x--, d++, isx += ic, isy -= is)
      *d = (UC8) src.ARef((isx + 32768) >> 16, (isy + 32768) >> 16);
  }
}


//= Fill in forward and backward drivable distances at various angles.
// distances are in inches straight forward or straight reverse in map
// marks up projection with scanned path (for debugging)
// returns 1 for valid data, 0 if robot cannot exist in given view

int jhcLocalOcc::clr_paths (double& fwd, double& rev, jhcImg& view) const
{
  double cx = view.XMidF(), cy = view.YMidF(), scan = lead / ipp;
  double rs = (rside + pad) / ipp, rb = (rback + pad) / ipp, rf = (rfwd + pad) / ipp;
  int yrev = (int) floor(cy - rb - scan), ymid = ROUND(cy), yfwd = (int) ceil(cy + rf + scan); 
  int xlf = (int) floor(cx - rs), xrt = (int) ceil(cx + rs), rw = xrt - xlf + 1;
  int x, y, sk = view.RoiSkip(rw), ln = view.Line();
  UC8 *s0, *s;

  // scan forward from middle of robot
  x = 0;
  s = view.RoiDest(xlf, ymid);
  for (y = ymid; (y <= yfwd) && (x <= 0); y++, s += sk)
    for (x = rw; x > 0; x--, s++)
      if (*s != 50)                        // only floor OK
        break;
      else
        *s = 230;                          // yellow
  fwd = ((y - 1) - (cy + rf)) * ipp;
  fwd = __min(fwd, lead);

  // scan backward from middle of robot
  x = 0;
  s0 = view.RoiDest(xlf, ymid - 1);
  for (y = ymid - 1; (y >= yrev) && (x <= 0); y--, s0 -= ln)
    for (s = s0, x = rw; x > 0; x--, s++)
      if (*s != 50)                        // only floor OK
        break;
      else
        *s = 180;                          // orange
  rev = ((cy - rb) - (y + 1)) * ipp;
  rev = __min(rev, lead);
  return 1;
}


///////////////////////////////////////////////////////////////////////////
//                               Navigation                              //
///////////////////////////////////////////////////////////////////////////

//= Pick travel direction and distance to achieve given stopping offset from target.
// target is "td" (in) away at angle "ta" (deg) relative to center of robot
// "stop" is the desired distance (in) from the front of the robot to the target

void jhcLocalOcc::Swerve (double& trav, double& head, double td, double ta, double stop) 
{
  double rads = D2R * ta, tx = -td * sin(rads), ty = td * cos(rads);
  double len, dx, dy, off, rem = td - stop, dr = PI / ndir, step = 180.0 / ndir, best = td;
  int dev, aim, win;

  // pick heading - go direct if final leg 
  aim = ROUND(fabs(ta) / step);
  if (ta < 0.0)
    aim = -aim;
  if ((dist[ndir + aim] + rfwd) >= rem)
    head = ta;
  else 
  {
    // find beam end (= robot middle) closest to target
    win = aim;
    for (dev = rt0; dev < lf1; dev++) 
    {
      rads = dev * dr;
      len = dist[ndir + dev];
      dx = tx + len * sin(rads);
      dy = ty - len * cos(rads);
      off = sqrt(dx * dx + dy * dy);
      if (off <= best)
      {
        win = dev;
        best = off;
      }
    }

    // aim direct if choice is close or no progress will be made
    if ((win == aim) || (dist[ndir + win] < glide))
      head = ta;
    else
      head = win * step;
  }

  // pick travel - reduce distance based on alignment
  trav = dist[ndir];
  if (fabs(head) > orient)
    trav = 0.0;
  else if (head == ta)
    trav = __max(0.0, __min(trav, rem));
}


//= Go mostly forward turning slightly if getting close to something.
// looks at several adjacent beams to make sure passageway is big enough

void jhcLocalOcc::Wander (double& trav, double& head)
{
  double half = R2D * asin((rside + chute) / glide), dr = 180.0 / ndir;
  int nd2 = 2 * ndir, off = ROUND(half / dr), span = 2 * off + 1;
  int edge, beam, mid, win = -ndir - 1;

  // backwards compatibility for ELI-model robots
  if (thin <= 0)
    span = 1;

  // find direction closest to forward that is sufficiently long
  for (edge = rt0; edge < lf1; edge++)
  {
    // see if composite beam center would be better than current winner
    mid = edge + off;
    if ((win < -ndir) || (abs(mid) < abs(win)))
    {
      // barf if any interior beam is too short
      for (beam = 0; beam < span; beam++)
        if (dist[(ndir + edge + beam) % nd2] < glide)
          break;
      if (beam >= span)
        win = mid;
    }
  }
 
  // get recommended heading and allowed distance  
  if (win >= -ndir)
    head = win * dr;
  else
    head = 90.0;
  if (fabs(head) > orient)
    trav = 0.0;
  else
    trav = dist[ndir];       // always directly forward
}


///////////////////////////////////////////////////////////////////////////
//                           Debugging Graphics                          //
///////////////////////////////////////////////////////////////////////////

//= Get the local region map, possibly rotating so that robot is always pointing upward.

int jhcLocalOcc::LocalMap (jhcImg &dest, int rot) const
{
  double rx0, ry0, xc = dest.XMidF(), yc = dest.YMidF();

  if (!dest.Valid(1))
    return Fatal("Bad image to jhcLocalOcc::LocalMap");
  if (rot <= 0)
    return dest.CopyArr(obst);
  robot_pose(rx0, ry0, dest, rot);
  return Rigid(dest, obst, -raim, xc, yc, rx0, ry0);
}


//= Get floor confidence value around the robot, possibly rotating so robot point up.

int jhcLocalOcc::Confidence (jhcImg &dest, int rot) const
{
  double rx0, ry0, xc = dest.XMidF(), yc = dest.YMidF();

  if (!dest.Valid(1))
    return Fatal("Bad image to jhcLocalOcc::Confidence");
  if (rot <= 0)
    return dest.CopyArr(conf);
  robot_pose(rx0, ry0, dest, rot); 
  return Rigid(dest, conf, -raim, xc, yc, rx0, ry0);
}


//= Show area of confidence map used for initial gating of motion. 

int jhcLocalOcc::Doormat (jhcImg& dest, int rot) const
{
  double rx0, ry0, rads = robot_pose(rx0, ry0, dest, rot), len = (rfwd + 0.5 * hmat) / ipp;
  double cx = rx0 + len * cos(rads), cy = ry0 + len * sin(rads);

  if (!dest.Valid(1))
    return Fatal("Bad image to jhcLocalOcc::Doormat");
  RectCent(dest, cx, cy, hmat / ipp, wmat / ipp, R2D * rads, 1, -7); 
  return 1;
}


//= Show cross at robot center.

int jhcLocalOcc::RobotMark (jhcImg& dest, int rot) const
{
  double rx0, ry0;

  if (!dest.Valid(1, 3))
    return Fatal("Bad image to jhcLocalOcc::RobotMark");
  robot_pose(rx0, ry0, dest, rot);
  return Cross(dest, rx0, ry0, 17, 17, 3, -5);  
}


// Show outline of robot body and direction arrow.

int jhcLocalOcc::RobotBody (jhcImg& dest, int rot) const
{
  double off = 0.5 * (rfwd - rback) / ipp, len = (rfwd + rback) / ipp, wid = 2.0 * rside / ipp; 
  double rx0, ry0, rads = robot_pose(rx0, ry0, dest, rot);
  double c = cos(rads), s = sin(rads), sz = 7.0;
  double fx = sz * c, fy = sz * s, dx = sz * s, dy = -sz * c;

  if (!dest.Valid(1, 3))
    return Fatal("Bad image to jhcLocalOcc::RobotBody");
  RectCent(dest, rx0 + off * c, ry0 + off * s, len, wid, R2D * rads, 3, -5);
  DrawLine(dest, rx0 + fx, ry0 + fy, rx0 - fx - dx, ry0 - fy - dy, 3, -5); 
  DrawLine(dest, rx0 + fx, ry0 + fy, rx0 - fx + dx, ry0 - fy + dy, 3, -5); 
  return 1;
}


//= Show robot heading direction as a line.

int jhcLocalOcc::RobotDir (jhcImg& dest, int rot) const
{
  double rx0, ry0, rads = robot_pose(rx0, ry0, dest, rot), len = 1.5 * dest.XDim();

  if (!dest.Valid(1, 3))
    return Fatal("Bad image to jhcLocalOcc::RobotDir");
  return DrawLine(dest, rx0, ry0, rx0 + len * cos(rads), ry0 + len * sin(rads), 3, -6);
}


//= Show distance robot can move in various directions without regard to reachability.
// skips if robot orientation is impossible, no guarantee orientation is reachable
// ray ends at position achievable by front of robot chassis (not middle point)

int jhcLocalOcc::Dists (jhcImg& dest, int rot) const
{
  double rx0, ry0, rads = robot_pose(rx0, ry0, dest, rot) - D2R * 180.0;
  double d, c, s, len, off = rside / ipp, dr = D2R * 180.0 / ndir;
  int dev, col = 180;

  if (!dest.Valid(1, 3))
    return Fatal("Bad images to jhcLocalOcc::Dists");
  for (dev = -ndir; dev < ndir; dev++, rads += dr)
    if ((d = dist[ndir + dev]) >= 0.0)
    {
      c = cos(rads);
      s = sin(rads);
      len = (rfwd + d) / ipp;
//      col = ((abs(dev) <= (ndir / 2)) ? 230 : 180);
      DrawLine(dest, rx0 + off * c, ry0 + off * s, rx0 + len * c, ry0 + len * s, 2, col);
    }
  return 1;
}


//= Show distance robot can move in various directions that it can actually achieve.
// skips all directions the robot cannot turn in place to reach
// if half > 0 then only shows forward +/- 90 and reverse +/- 75 degs

int jhcLocalOcc::Paths (jhcImg& dest, int half, int rot) const
{
  double d, c, s, len, off = rside / ipp, dr = D2R * 180.0 / ndir;
  double rx0, ry0, rads, rads0 = robot_pose(rx0, ry0, dest, rot);
  int i, dev, f0 = rt0, f1 = lf1, b0 = f0, b1 = f1, nd2 = 2 * ndir, fcol = 230;

  if (!dest.Valid(1, 3))
    return Fatal("Bad images to jhcLocalOcc::Paths");

  // adjust for partial display of paths
  if (half > 0)
  {
    f0 = -ndir / 2;
    f1 =  ndir / 2;
    f0 = __max(f0, rt0);
    f1 = __min(f1, lf1);
    b0 = f0 + 1;
    b1 = f1 - 1;
//    fcol = 180;
  }

  // backward travel (might duplicate forward at 180 degs opposite)
  rads = rads0 + b0 * dr;
  for (dev = b0; dev <= b1; dev++, rads += dr)
  {
    i = (nd2 + dev) % nd2;
//    dev2 = i - ndir;
    if ((d = dist[i]) >= 0.0)
    {
      c = cos(rads);
      s = sin(rads);
      len = (rfwd + dist[i]) / ipp;
      DrawLine(dest, rx0 - off * c, ry0 - off * s, rx0 - len * c, ry0 - len * s, 3, 180); 
    }
  }

  // forward travel (preferred, so yellow takes precedence)  
  rads = rads0 + f0 * dr;
  for (dev = f0; dev <= f1; dev++, rads += dr)
    if (((d = dist[ndir + dev]) > 0.0) || (half > 0))
    {
      c = cos(rads);
      s = sin(rads);
      len = (rfwd + d) / ipp;
      DrawLine(dest, rx0 + off * c, ry0 + off * s, rx0 + len * c, ry0 + len * s, 3, fcol);
    }
  return 1;
}


//= Show commanded motion as a line emanating from robot to where front will end up.

int jhcLocalOcc::RobotCmd (jhcImg& dest, double head, double trav) const
{
  double rx0, ry0, c, s, off = rside / ipp, len = (trav + rfwd) / ipp, rads = D2R * head;

  if (!dest.Valid(1, 3))
    return Fatal("Bad images to jhcLocalOcc::RobotCmd");
  if (trav == 0.0)
    return 1;

  if (trav < 0.0)
    rads += PI;
  c = cos(rads);
  s = sin(rads);
  robot_pose(rx0, ry0, dest, 0);
  return DrawLine(dest, rx0 - off * s, ry0 + off * c, rx0 - len * s, ry0 + len * c, 3, 230);
}


//= Figures out full-sized image coords for robot center and returns heading in radians.
// if rot > 0 then robot always points upwards, otherwise takes heading from "raim'

double jhcLocalOcc::robot_pose (double& rx0, double& ry0, const jhcImg& ref, int rot) const
{ 
  rx0 = ref.XMidF() + rx / ipp; 
  ry0 = ref.YMidF() + ry / ipp;
  if (rot > 0)
    return(D2R * 90.0);
  return(D2R * (raim + 90.0));
}


//= Show robot's recent trajectory (only in rotated map).

int jhcLocalOcc::Tail (jhcImg& dest, double secs) const
{
  double x, y, xc = dest.XMidF(), yc = dest.YMidF(), px = xc, py = yc;
  int i, j, n = ROUND(secs * rate) + 1;

  if (!dest.Valid(1, 3) || !dest.SameSize(obst))
    return Fatal("Bad images to jhcLocalOcc::Tail");
  n = __min(n, nh);
  for (i = 1; i < n; i++)
  {
    j = ((fill + tail) - i) % tail;    // modulo neg is neg!
    x = xc + xhist[j] / ipp;
    y = yc + yhist[j] / ipp;
    if ((ROUND(x) != ROUND(px)) || (ROUND(y) != ROUND(py)))
    {
      DrawLine(dest, px, py, x, y, 5, 1);
      px = x;
      py = y;
    }
  }
  return 1;
}


//= Draw field of view limits on simple forward aimed sensor scan.
// Note: for beam-only sensor images, not full-sized overhead terrain layouts

int jhcLocalOcc::BeamEdges (jhcImg& dest) const
{
  double hw = 0.5 * dest.XDim(), h = dest.YDim(), dx = 0.5 * h * InputW() / kf;

  if (!dest.Valid(1, 3))
    return Fatal("Bad images to jhcLocalOcc::BeamEdges");
  if (minit <= 0)
    return 0;
  DrawLine(dest, hw, 0.0, hw - dx, h, 1, -5);
  DrawLine(dest, hw, 0.0, hw + dx, h, 1, -5);
  return 1;
}


//= Show rough active depth zone of sensor in overhead map image.
// diminishes edges of beam appropriately but ignores roll
// Note: only configured to work for large non-normalized map images (not spin)

int jhcLocalOcc::ScanBeam (jhcImg& dest) const
{
  if (!dest.Valid(1, 3) || !dest.SameSize(obst))
    return Fatal("Bad images to jhcLocalOcc::ScanBeam");
  if (minit <= 0)
    return 0;

  // figure out sides of rangefinder imaging cone
  double hh = 0.5 * hfov, lf = hh - dlf, rt = hh - drt;
  double a1 = D2R * (p0[0] + lf), ej1 = 1.2 * dej / (ipp * cos(D2R * lf));
  double a2 = D2R * (p0[0] - rt), ej2 = 1.2 * dej / (ipp * cos(D2R * rt));
  double kx0 = dest.XMidF() + cx[0] / ipp, ky0 = dest.YMidF() + cy[0] / ipp;
  double kx1 = kx0 + ej1 * cos(a1), ky1 = ky0 + ej1 * sin(a1);
  double kx2 = kx0 + ej2 * cos(a2), ky2 = ky0 + ej2 * sin(a2);

  DrawLine(dest, kx0, ky0, kx1, ky1, 1, -5);
  DrawLine(dest, kx1, ky1, kx2, ky2, 1, -5);
  DrawLine(dest, kx2, ky2, kx0, ky0, 1, -5);
  return 1;
}


//= Draw a circle on map for some sort of target the robot is trying to reach.
// (tx ty) is the target location in inches relative to the robot (y is forward)
// if polar >= 0 then tx is distance to target and ta is angle (in degs)
// only configured to work for large fixed map images (not spin)

int jhcLocalOcc::Target (jhcImg& dest, double tx, double ty, int polar) const 
{
  double trads, cx = dest.XMidF(), cy = dest.YMidF(), dx = tx, dy = ty;

  if (!dest.Valid(1, 3) || !dest.SameSize(obst))
    return Fatal("Bad images to jhcLocalOcc::Target");
  if (polar > 0)
  {
    trads = D2R * (ty + 90.0);
    dx = tx * cos(trads);
    dy = tx * sin(trads);
  }
  cx += dx / ipp;
  cy += dy / ipp;
  CircleEmpty(dest, cx, cy, 6.0 / ipp, 3, -8);   // black circle
  Cross(dest, cx, cy, 17, 17, 3, -5);            // magenta cross
  return 1;
}
