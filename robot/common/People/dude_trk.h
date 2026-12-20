// dude_trk.h : person tracker using OpenCV YuNet and MOSSE in bg thread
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

// Maintains a list of observed people each having a consistent track index. 
// Starts up a new track when an umatched face is detected. With a limited
// number of trackers, an exisiting index might need to be recycled for this.
// Recycles least recently seen people first, followed by farthest/smallest.

// NOTE: needs opencv_world4100.dll (from opencv-contrib = 93 MB not 63 MB)

#pragma once

// define DEXP_Y (uses other DLLs whose header files define DEXP)

#ifdef __linux__
  #define DEXP_Y             // nothing special needed for Linux shared lib
#else 

  // function declarations
  #ifndef DEXP_Y
    #ifdef DUDETRK_EXPORTS
      #define DEXP_Y __declspec(dllexport)
    #else
      #define DEXP_Y __declspec(dllimport)
    #endif
  #endif

  // link to library stub
  #ifndef DUDETRK_EXPORTS
    #pragma comment(lib, "dude_trk.lib")
  #endif

#endif


///////////////////////////////////////////////////////////////////////////
//                           Main Functions                              //
///////////////////////////////////////////////////////////////////////////

//= Set focal length, image size, and subsampling for system (0 if far).
// can optionally adjust detection threshold, limit number of tracked people 
// returns 1 if okay, 0 or negative for problem

extern "C" DEXP_Y int dude_init (double f, int w =640, int h =480, int sub =0, 
                                 double th =0.75, int ntrk =8);


//= Start looking for people in image from cameraw with given height and tilt.
// image is BGR left-to-right bottom-up, assumes buffer has enough pixels
// returns 1 if okay, 0 or negative for problem
// Note: browsing results are NOT stable while dude_start() is running!

extern "C" DEXP_Y int dude_start (const unsigned char *src, double ht =0.0, double tilt =0.0);


//= Determine if person tracker is ready with results for last frame.
// can automatically block for up to "ms" milleseconds if not ready
// returns -1 if still working, else limit on track index max value
// Note: browsing results are NOT stable while dude_start() is running!

extern "C" DEXP_Y int dude_rdy (int ms =0);


//= Shut down processing then clean up structures.

extern "C" DEXP_Y void dude_done ();


///////////////////////////////////////////////////////////////////////////
//                          Detection Browsing                           //
///////////////////////////////////////////////////////////////////////////

//= Get status of a particular person track (not all indices in range are valid).
// returns -1 = invalid, 0 = new track, 1 = face detected, 2 = just tracked
// Note: if an index is reported as "new" it now represents a different person

extern "C" DEXP_Y int dude_ok (int i);


//= For specified person track give approximate head position in view coord system.
// assumes camera at origin looking along y axis with given tilt (x to right, z up)
// returns gaze wrt camera direction, +180 if no face detected, -180 if invalid

extern "C" DEXP_Y double dude_xyz (double& wx, double& wy, double& wz, int i);


//= For specified person track give face bounding box in submitted image.
// (xc yc) is box center, yc adjusted for bottom-up input buffer
// returns face detection score, 0 if just tracked, negative if invalid or not seen

extern "C" DEXP_Y double dude_face (int& xc, int& yc, int& w, int& h, int i);


//= For specified person track give upper torso bounding box in submitted image.
// (xc yc) is box center, yc adjusted for bottom-up input buffer
// returns number of cycles frozen with no face, 0 if found, negative if invalid 
// Note: included mostly for debugging purposes

extern "C" DEXP_Y int dude_torso (int& xc, int& yc, int& w, int& h, int i);


//= Caches most of the information about each face in a big internal array.
//   index   0   1   2  3  4   5   6  7    8  9
//   info  = ok trk (wx wy wz) gz (fx fy) (fw fh) 
// array values remain valid until next call of this function
// returns number of entries and binds pointer to array (stays the same) 

extern "C" DEXP_Y int dude_data (float (*info)[10]);




