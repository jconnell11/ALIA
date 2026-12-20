// jhcAliaSAPI.h : speech and loop timing interface for ALIA reasoner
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

#pragma once

#include "jhcGlobal.h"

#include "Acoustic/jhcSpeechX.h"       // common audio
#include "Acoustic/jhcSpeechWeb.h"

#include "Action/jhcAliaCore.h"        // common robot

#include "Data/jhcParam.h"             // common video
#include "Interface/jms_x.h"


//= Speech and loop timing interface for ALIA reasoner
// largely funnels speech back and forth from reasoning engine

class jhcAliaSAPI : public jhcAliaCore
{
// PRIVATE MEMBER VARIABLES
private:
  // speech input and TTS status
  char alist[1000];
  UL32 awake;
  int typing;

  // reasoning interface
  char lastin[500], input[500];
  char output[500], pend[500], delayed[500];
  UL32 yack;
  int done;


// PRIVATE MEMBER PARAMETERS
private:
  // timing parameters
  double stretch, splag, wait;  


// PROTECTED MEMBER VARIABLES
protected:
  // full speech controls
  jhcSpeechX sp;                       // includes standard TTS
  jhcSpeechWeb web;                    // dictation input only


// PUBLIC MEMBER VARIABLES
public:
  jhcParam tps;

  // externally settable I/O parameters
  int spin, amode, tts, p0, r0;


// PUBLIC MEMBER FUNCTIONS
public:
  // creation and initialization
  ~jhcAliaSAPI ();
  jhcAliaSAPI ();
  int Attending () const {return((awake != 0) ? 1 : 0);}
  int SpeechIn () const {return spin;}
  int SpeechRC () const;
  int BusyTTS () const {return((sp.Talking() > 0) ? 1 : 0);}
  int Viseme () const {return sp.Talking();}
  void UserVoice (const char *name);

  // main functions
  int Reset (const char *rname =NULL, const char *vname =NULL, int cvt =0);
  int VoiceInit ();
  int UpdateSpeech ();
  int Consider (int stare =0);
  void Listen () {if (spin > 0) sp.Update();}
  void Done (int save =0, int batt =-1);

  // intercepted I/O
  bool Accept (const char *in, int quit =0);
  const char *NewInput (int clean =1);
  const char *NewOutput ();

  // debugging
  void SpeakError (const char *msg) 
    {sp.InitTTS(); sp.Say(msg); sp.Finish(5.0);}


// PROTECTED MEMBER FUNCTIONS
protected:
  // processing parameters
  int time_params (const char *fname);


// PRIVATE MEMBER FUNCTIONS
private:
  // main functions
  int add_sp_vocab (const char *fname, int rpt);
  void kern_gram ();
  void base_gram (const char *list);
  void prosody (int& p, int& r, int bits) const;
  void xfer_input ();
  int syllables (const char *txt) const;
  const char *blip_txt (int cutoff);

  // speech overrides for new words 
  void sp_listen (int doit);
  void gram_add (const char *cat, const char *wd, int lvl);

};





