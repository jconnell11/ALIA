// jhcAreaMap.h : interface class for large-scale overhead map around robot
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

#include "Geometry/jhcMatrix.h"


//= Interface class for large-scale overhead map around robot.
// Map* fcns concern overhead map, View* fcns concern frontal color camera
// typically bound to jhcOverhead3D class

class jhcAreaMap
{
// PUBLIC MEMBER FUNCTIONS
public:
  // main functions
  virtual void MapPose (const jhcMatrix& vp, const jhcMatrix& vd,
                        const jhcMatrix& cp, const jhcMatrix& cd) =0;
  virtual void MapBuild (const jhcImg& d16) =0;
  virtual const jhcImg& Map () const =0;

  // overhead map functions
  virtual int ViewW () const =0;
  virtual int ViewH () const =0;
  virtual int MapW () const =0;
  virtual int MapH () const =0;
  virtual double PPI () const =0;
  virtual double HMIN () const =0;
  virtual double HMAX () const =0;
  virtual double MX0 () const =0;
  virtual double MY0 () const =0;
  virtual int I2Z (double ht) const =0;

  // coordinate conversions
  virtual void SensorXYZ (jhcMatrix& spos, const jhcMatrix& mpos) const =0;
  virtual void MapXYZ (jhcMatrix& mpos, const jhcMatrix& spos) const =0;
  virtual void ViewGeom (int view =0) =0;
  virtual int ViewPt (double& ix, double& iy, const jhcMatrix& w, double sc =1.0) const =0;
  virtual double ViewScale (const jhcMatrix& w, double sc =1.0) const =0;

};
