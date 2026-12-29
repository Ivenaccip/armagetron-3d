/*

*************************************************************************

ArmageTron -- Just another Tron Lightcycle Game in 3D.
Copyright (C) 2000  Manuel Moos (manuel@moosnet.de)

**************************************************************************

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.

***************************************************************************

*/

#include "cockpit/cCockpit.h"
#include "eFloor.h"
#include "eTerrain.h"
#include "gCityLook.h"
#include "gFeel3D.h"
#include "tValue.h"
#include "values/vParser.h"
#include "cockpit/cGauges.h"
#include "cockpit/cLabel.h"
#include "cockpit/cMap.h"
#include "cockpit/cCamview.h"
#include "cockpit/cRectangle.h"
#include "nConfig.h"

#ifndef DEDICATED

#include "tToDo.h"

#include "ePlayer.h"
#include "gCity3D.h"
#include "gCycle.h"
#include "eTimer.h"
#include "eTeam.h"
#include "eCamera.h"
#include "rRender.h"
#include "rFont.h"
#include "rScreen.h"
#include "eSensor.h"
#include <iostream>
#include "eSoundMixer.h"
#include "eGrid.h"
#include "eAdvWall.h"
#include "gWall.h"
#include "tLocale.h"
#include <sstream>
#include <algorithm>
#include <vector>

#include <time.h>

static void parsecockpit () {
    FOREACH_COCKPIT(i) {
        (*i)->ProcessCockpit();
    }
}

static void readjust_cockpit () {
    FOREACH_COCKPIT(i) {
        (*i)->Readjust();
    }
}

static rCallbackAfterScreenModeChange reloadft(&readjust_cockpit);

static tString cockpit_file("Anonymous/standard-0.0.1.aacockpit.xml");
static tConfItem<tString> cf("COCKPIT_FILE",cockpit_file,&parsecockpit);

typedef std::pair<tString, tValue::Callback<cCockpit>::cb_ptr> cbpair;
static const cbpair cbarray[] = {
                                    cbpair(tString("player_rubber")       , &cCockpit::cb_CurrentRubber),
                                    cbpair(tString("player_acceleration") , &cCockpit::cb_CurrentAcceleration),
                                    cbpair(tString("current_ping")        , &cCockpit::cb_CurrentPing),
                                    cbpair(tString("player_speed")        , &cCockpit::cb_CurrentSpeed),
                                    cbpair(tString("max_speed")           , &cCockpit::cb_MaxSpeed),
                                    cbpair(tString("player_brakes")       , &cCockpit::cb_CurrentBrakingReservoir),
                                    cbpair(tString("player_nitro")        , &cCockpit::cb_CurrentNitro3D),
                                    cbpair(tString("enemies_alive")       , &cCockpit::cb_AliveEnemies),
                                    cbpair(tString("friends_alive")       , &cCockpit::cb_AliveTeammates),
                                    cbpair(tString("current_framerate")   , &cCockpit::cb_Framerate),
                                    cbpair(tString("time_since_start")    , &cCockpit::cb_RunningTime),
                                    cbpair(tString("current_minutes")     , &cCockpit::cb_CurrentTimeMinutes),
                                    cbpair(tString("current_hours")       , &cCockpit::cb_CurrentTimeHours),
                                    cbpair(tString("current_hours12h")    , &cCockpit::cb_CurrentTimeHours12h),
                                    cbpair(tString("current_seconds")     , &cCockpit::cb_CurrentTimeSeconds),
                                    cbpair(tString("current_score")       , &cCockpit::cb_CurrentScore),
                                    cbpair(tString("top_score")           , &cCockpit::cb_TopScore),
                                    cbpair(tString("top_other_score")     , &cCockpit::cb_TopOtherScore),
                                    cbpair(tString("current_score_team")  , &cCockpit::cb_CurrentScoreTeam),
                                    cbpair(tString("top_score_team")      , &cCockpit::cb_TopScoreTeam),
                                    cbpair(tString("top_other_score_team"), &cCockpit::cb_TopOtherScoreTeam),
                                    cbpair(tString("fastest_speed")       , &cCockpit::cb_FastestSpeed),
                                    cbpair(tString("fastest_name")        , &cCockpit::cb_FastestName),
                                    cbpair(tString("fastest_speed_round") , &cCockpit::cb_FastestSpeedRound),
                                    cbpair(tString("fastest_name_round")  , &cCockpit::cb_FastestNameRound),
                                    cbpair(tString("time_to_impact_front"), &cCockpit::cb_TimeToImpactFront),
                                    cbpair(tString("time_to_impact_right"), &cCockpit::cb_TimeToImpactRight),
                                    cbpair(tString("time_to_impact_left") , &cCockpit::cb_TimeToImpactLeft),
                                    cbpair(tString("current_song")        , &cCockpit::cb_CurrentSong),
                                    cbpair(tString("current_name")        , &cCockpit::cb_CurrentName),
                                    cbpair(tString("current_colored_name"), &cCockpit::cb_CurrentColoredName),
                                    cbpair(tString("current_pos_x")       , &cCockpit::cb_CurrentPosX),
                                    cbpair(tString("current_pos_y")       , &cCockpit::cb_CurrentPosY)
                                };
std::map<tString, tValue::Callback<cCockpit>::cb_ptr> const stc_callbacks(cbarray, cbarray+sizeof(cbarray)/sizeof(cbpair));

std::set<tString> stc_forbiddenCallbacks;
#endif
static tString stc_forbiddenCallbacksString;
#ifndef DEDICATED

std::list<cCockpit *> cCockpit::m_Cockpits;

static void reparseforbiddencallbacks(void) {
    stc_forbiddenCallbacks.clear();

    tString callbacks = stc_forbiddenCallbacksString + ":"; //add the extra separator, makes things easier

    size_t pos = 0;
    size_t next;
    while((next = callbacks.find(':', pos)) != tString::npos) {
        tString callback = callbacks.SubStr(pos, next - pos);
        if(stc_callbacks.count(callback)) {
            stc_forbiddenCallbacks.insert(callback);
        }
        pos = next+1;
    }
    parsecockpit();
}

static nSettingItem<tString> fcs("FORBID_COCKPIT_DATA", stc_forbiddenCallbacksString,&reparseforbiddencallbacks);
#else
static nSettingItem<tString> fcs("FORBID_COCKPIT_DATA", stc_forbiddenCallbacksString);
#endif
#ifndef DEDICATED


cCockpit::~cCockpit() {
    ClearWidgets();
    m_Cockpits.remove(this);
}
cCockpit::cCockpit(cockpit_type type) :
        m_Type(type),
        m_Cam(all),
        m_Player(0),
        m_FocusPlayer(0),
        m_ViewportPlayer(0),
m_FocusCycle(0) {
    m_Cockpits.push_back(this);
    ProcessCockpit();
}

void cCockpit::ClearWidgets(void) {
    //while(!m_Widgets_perplayer.empty()) {
    //    delete m_Widgets_perplayer.front();
    //    m_Widgets_perplayer.pop_front();
    //}
    //while(!m_Widgets_rootwindow.empty()) {
    //    delete m_Widgets_rootwindow.front();
    //    m_Widgets_rootwindow.pop_front();
    //}
    m_Widgets.clear();
    //m_Widgets_perplayer.clear();
    //m_Widgets_cycles.clear();
    m_EventHandlers.clear();
}

void cCockpit::SetPlayer(ePlayer *player) {
    m_Player = player;
    m_ViewportPlayer = m_FocusPlayer = m_Player->netPlayer;
    if (player->cam) {
        for(int i =0 ; i< se_PlayerNetIDs.Len(); i++){
            ePlayerNetID *testPlayer = se_PlayerNetIDs[i];
            if(const eGameObject *testCycle = testPlayer->Object()) {
                if(player->cam->Center() == testCycle) {
                    m_FocusPlayer = testPlayer;
                }
            }
        }
    }
    if(m_FocusPlayer != 0) {
        m_FocusCycle = dynamic_cast<gCycle *>(m_FocusPlayer->Object());
    } else {
        m_FocusCycle = 0;
    }
}

//callbacks
tValue::BasePtr cCockpit::cb_CurrentRubber(void) {
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    return tValue::BasePtr(new tValue::Float(m_FocusCycle->GetRubber()));
}
tValue::BasePtr cCockpit::cb_CurrentAcceleration(void) {
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    return tValue::BasePtr(new tValue::Float(m_FocusCycle->GetAcceleration()));
}
tValue::BasePtr cCockpit::cb_CurrentPing(void) {
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    return tValue::BasePtr(new tValue::Int((int)(m_ViewportPlayer->ping*1000)));
}
tValue::BasePtr cCockpit::cb_CurrentSpeed(void) {
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    return tValue::BasePtr(new tValue::Float(m_FocusCycle->Speed()));
}
tValue::BasePtr cCockpit::cb_MaxSpeed(void) {
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    return tValue::BasePtr(new tValue::Int( static_cast<int>(ceil( m_FocusCycle->MaximalSpeed() / 10.) *10)));
}
tValue::BasePtr cCockpit::cb_CurrentBrakingReservoir(void) {
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    return tValue::BasePtr(new tValue::Float(m_FocusCycle->GetBrakingReservoir()));
}
tValue::BasePtr cCockpit::cb_CurrentNitro3D(void) {
    // 3D fork: only shown where jumping is possible
    if(m_Type == VIEWPORT_TOP || !sg_CycleJumpEnabled() || eTerrain::Current().IsFlat()) return tValue::BasePtr(new tValue::Base());
    return tValue::BasePtr(new tValue::Float(m_FocusCycle->NitroFraction3D()));
}
tValue::BasePtr cCockpit::cb_AliveEnemies(void){
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    int aliveenemies=0;
    eTeam *curr = GetCurrentOrFocusedPlayer()->CurrentTeam();
    unsigned short int max = se_PlayerNetIDs.Len();
    for(unsigned short int i=0;i<max;i++){
        ePlayerNetID *p=se_PlayerNetIDs(i);
        if(p->Object() && p->Object()->Alive() && p->CurrentTeam() != curr)
            aliveenemies++;
    }
    return tValue::BasePtr(new tValue::Int(aliveenemies));
}
tValue::BasePtr cCockpit::cb_AliveTeammates(void){
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    int alivemates=0;
    eTeam *curr = GetCurrentOrFocusedPlayer()->CurrentTeam();
    unsigned short int max = se_PlayerNetIDs.Len();
    for(unsigned short int i=0;i<max;i++){
        ePlayerNetID *p=se_PlayerNetIDs(i);
        if(p->Object() && p->Object()->Alive() && p->CurrentTeam() == curr)
            alivemates++;
    }
    return tValue::BasePtr(new tValue::Int(alivemates));
}

tValue::BasePtr cCockpit::cb_Framerate(void){

    int fps = se_FPS();

    return tValue::BasePtr(new tValue::Int(fps));
}

tValue::BasePtr cCockpit::cb_RunningTime(void){
    return tValue::BasePtr(new tValue::Float(tSysTimeFloat()));
}

tValue::BasePtr cCockpit::cb_CurrentTimeHours(void){
    struct tm* thisTime;
    time_t rawtime;

    time ( &rawtime );
    thisTime = localtime ( &rawtime );

    return tValue::BasePtr(new tValue::Int(thisTime->tm_hour));
}

tValue::BasePtr cCockpit::cb_CurrentTimeHours12h(void){
    struct tm* thisTime;
    time_t rawtime;

    time ( &rawtime );
    thisTime = localtime ( &rawtime );

    return tValue::BasePtr(new tValue::Int((thisTime->tm_hour+11)%12+1));
}

tValue::BasePtr cCockpit::cb_CurrentTimeMinutes(void){
    struct tm* thisTime;
    time_t rawtime;

    time ( &rawtime );
    thisTime = localtime ( &rawtime );

    return tValue::BasePtr(new tValue::Int(thisTime->tm_min));
}

tValue::BasePtr cCockpit::cb_CurrentTimeSeconds(void){
    struct tm* thisTime;
    time_t rawtime;

    time ( &rawtime );
    thisTime = localtime ( &rawtime );

    return tValue::BasePtr(new tValue::Int(thisTime->tm_sec));
}

REAL stc_fastestSpeedRound = .0;
REAL stc_fastestSpeed;
tString stc_fastestNameRound;
tString stc_fastestName;
int stc_topScore;

tValue::BasePtr cCockpit::cb_CurrentScore(void){
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    return tValue::BasePtr(new tValue::Int(GetCurrentOrFocusedPlayer()->TotalScore()));
}
tValue::BasePtr cCockpit::cb_TopScore(void){
    return tValue::BasePtr(new tValue::Int(stc_topScore));
}
tValue::BasePtr cCockpit::cb_TopOtherScore(void){
    int top = 0;
    ePlayerNetID *curr = GetCurrentOrFocusedPlayer();
    for(int i = se_PlayerNetIDs.Len() - 1;i >= 0; i--){
        ePlayerNetID *p = se_PlayerNetIDs(i);
        if(p != curr && p->Score() > top){
            top = p->Score();
        }
    }
    return tValue::BasePtr(new tValue::Int(top));
}

tValue::BasePtr cCockpit::cb_CurrentScoreTeam(void){
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    return tValue::BasePtr(new tValue::Int(GetCurrentOrFocusedPlayer()->CurrentTeam()->Score()));
}
tValue::BasePtr cCockpit::cb_TopScoreTeam(void){
    int max = 0;
    for(int i=0;i<eTeam::teams.Len();++i){
        eTeam *t = eTeam::teams(i);
        if(t->Score() > max) max = t->Score();
    }
    return tValue::BasePtr(new tValue::Int(max));
}
tValue::BasePtr cCockpit::cb_TopOtherScoreTeam(void){
    int top = 0;
    eTeam *curr = GetCurrentOrFocusedPlayer()->CurrentTeam();
    for(int i = eTeam::teams.Len() - 1;i >= 0; i--){
        eTeam *t = eTeam::teams(i);
        if(t != curr && t->Score() > top){
            top = t->Score();
        }
    }
    return tValue::BasePtr(new tValue::Int(top));
}

static void stc_updateFastest() {
    stc_fastestSpeed = 0.;
    stc_topScore = 0;
    for(int i =0 ; i< se_PlayerNetIDs.Len(); i++){
        ePlayerNetID *p = se_PlayerNetIDs[i];

        if(gCycle *h = (gCycle*)(p->Object())){
            if (h->Speed()>stc_fastestSpeedRound && h->Alive()){
                stc_fastestSpeedRound =  (float) h->Speed();  // changed to float for more accuracy in reporting top speed
                stc_fastestNameRound = p->GetName();
            }
            if (h->Speed()>stc_fastestSpeed && h->Alive()){
                stc_fastestSpeed =  (float) h->Speed();  // changed to float for more accuracy in reporting top speed
                stc_fastestName = p->GetName();
            }
        }
        int thisscore = se_PlayerNetIDs[i]->TotalScore();
        if(thisscore>stc_topScore)
            stc_topScore=thisscore;
    }
}

static rPerFrameTask stcuf(&stc_updateFastest);

tValue::BasePtr cCockpit::cb_FastestSpeedRound(void){
    return tValue::BasePtr(new tValue::Float(stc_fastestSpeedRound));
}

tValue::BasePtr cCockpit::cb_FastestNameRound(void){
    return tValue::BasePtr(new tValue::String(stc_fastestNameRound));
}

tValue::BasePtr cCockpit::cb_FastestSpeed(void){
    return tValue::BasePtr(new tValue::Float(stc_fastestSpeed));
}

tValue::BasePtr cCockpit::cb_FastestName(void){
    return tValue::BasePtr(new tValue::String(stc_fastestName));
}

tValue::BasePtr cCockpit::cb_TimeToImpactFront(void){
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    eSensor test(m_FocusCycle, m_FocusCycle->Position(), m_FocusCycle->Direction());
    test.detect(5.*m_FocusCycle->Speed());
    return tValue::BasePtr(new tValue::Float(test.hit/m_FocusCycle->Speed()));
}
tValue::BasePtr cCockpit::cb_TimeToImpactRight(void){
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    eSensor test(m_FocusCycle, m_FocusCycle->Position(), m_FocusCycle->Direction().Turn(0,-1));
    test.detect(5.*m_FocusCycle->Speed());
    return tValue::BasePtr(new tValue::Float(test.hit/m_FocusCycle->Speed()));
}
tValue::BasePtr cCockpit::cb_TimeToImpactLeft(void){
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    eSensor test(m_FocusCycle, m_FocusCycle->Position(), m_FocusCycle->Direction().Turn(0,1));
    test.detect(5.*m_FocusCycle->Speed());
    return tValue::BasePtr(new tValue::Float(test.hit/m_FocusCycle->Speed()));
}

tValue::BasePtr cCockpit::cb_CurrentSong(void){
    return tValue::BasePtr(new tValue::String(eSoundMixer::GetMixer().GetCurrentSong()));
}

tValue::BasePtr cCockpit::cb_CurrentName(void) {
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    return tValue::BasePtr(new tValue::String(tString(m_FocusPlayer->GetName())));
}

tValue::BasePtr cCockpit::cb_CurrentColoredName(void) {
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    tColoredString ret;
    ret << *m_FocusPlayer;
    return tValue::BasePtr(new tValue::String(ret));
}

tValue::BasePtr cCockpit::cb_CurrentPosX(void) {
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    return tValue::BasePtr(new tValue::Float(m_FocusCycle->Position().x));
}

tValue::BasePtr cCockpit::cb_CurrentPosY(void) {
    if(m_Type == VIEWPORT_TOP) return tValue::BasePtr(new tValue::Base());
    return tValue::BasePtr(new tValue::Float(m_FocusCycle->Position().y));
}

cCockpit* cCockpit::_instance = 0;

void cCockpit::ProcessCockpit(void) {
    ClearWidgets();

    if (!LoadWithParsing(cockpit_file)) return;
    node cur = GetFileContents();
    if(!cur) {
        tERR_WARN("No Cockpit node found!");
    }
    if (m_Path.Type() != "aacockpit") {
        tERR_WARN("Type 'aacockpit' expected, found '" << cur.GetProp("type") << "' instead");
        return;
    }
    if (cur.IsOfType("Cockpit")) {
        ProcessWidgets(cur);
        if(sr_screenWidth != 0) Readjust();
        return;
    } else {
        tERR_WARN("Found a node of type '" + cur.GetName() + "' where type 'Cockpit' was expected");
        return;
    }
}

void cCockpit::ProcessWidgets(node cur) {
    std::map<tString, node> templates;
    for(cur = cur.GetFirstChild(); cur; ++cur) {
        if (cur.IsOfType("text") || cur.IsOfType("comment")) continue;
        if (cur.IsOfType("WidgetTemplate")) {
            templates[cur.GetProp("id")] = cur;
            continue;
        }
        switch (m_Type) {
        case VIEWPORT_TOP:
            if(cur.GetProp("viewport") != "top") {
                continue;
            }
            break;
        case VIEWPORT_CYCLE:
            if(cur.GetProp("viewport") != "cycle") {
                continue;
            }
            break;
        case VIEWPORT_ALL:
            if(cur.GetProp("viewport") != "all") {
                continue;
            }
            break;
        }
        cWidget::Base_ptr widget_ptr = ProcessWidgetType(cur);
        if(!widget_ptr) {
            tERR_WARN("Unknown Widget type '" + cur.GetName() + "'");
            continue;
        }
        cWidget::Base &widget = *widget_ptr;

        widget.SetCockpit(this);
        widget.ParseTemplate(true);

        //Process all templates first
        tString use(cur.GetProp("usetemplate"));

        use += " "; //add the extra seperator, makes things easier
        int pos = 0;
        int next;
        while((next = use.find(' ', pos)) != -1) {
            tString thisuse = use.SubStr(pos, next - pos);
            if(templates.count(thisuse)) {
                ProcessWidget(templates[thisuse], widget);
            } else if (!thisuse.empty()) {
                tERR_WARN(tString("Nothing known about template id '") + thisuse + "'.");
            }
            pos = next+1;
        }

        widget.ParseTemplate(false);
        ProcessWidget(cur, widget);
        m_Widgets.push_back(widget_ptr.release());
    }
}

void cCockpit::ProcessWidget(node cur, cWidget::Base &widget) {
    ProcessWidgetCamera(cur, widget);
    int num;
    cur.GetProp("toggle", num);
    AddEventHandler(num, &widget);
    widget.SetDefaultState(cur.GetPropBool("toggleDefault"));
    widget.SetSticky(cur.GetPropBool("toggleSticky"));
    ProcessWidgetCore(cur, widget);
    widget.PostParsingProcess();
}

void cCockpit::AddEventHandler(int id, cWidget::Base *widget) {
    m_EventHandlers.insert(std::pair<int, cWidget::Base *>(id, widget));
}

cWidget::Base_ptr cCockpit::ProcessWidgetType(node cur) {
    if(cur.IsOfType("NeedleGauge"))
        return cWidget::Base_ptr(new cWidget::NeedleGauge());
    if(cur.IsOfType("BarGauge"))
        return cWidget::Base_ptr(new cWidget::BarGauge());
    if(cur.IsOfType("VerticalBarGauge"))
        return cWidget::Base_ptr(new cWidget::VerticalBarGauge());
    if(cur.IsOfType("Label"))
        return cWidget::Base_ptr(new cWidget::Label());
    if(cur.IsOfType("Map"))
        return cWidget::Base_ptr(new cWidget::Map());
    if(cur.IsOfType("Camview")) {
    	cWidget::Camview *w = new cWidget::Camview();
    	w->Process(cur);
        return cWidget::Base_ptr(w);
    }
    if(cur.IsOfType("Rectangle"))
        return cWidget::Base_ptr(new cWidget::Rectangle());
    return cWidget::Base_ptr();
}

void cCockpit::ProcessWidgetCamera(node cur, cWidget::Base &widget) {
    tString cam(cur.GetProp("camera"));
    if(cam.size() == 0) {
        tERR_WARN("Empty camera string");
        widget.SetCam(all);
    }
    std::map<tString, unsigned> cams;
    cams[tString("custom")] = custom;
    cams[tString("follow")] = follow;
    cams[tString("free")] = free;
    cams[tString("in")] = in;
    cams[tString("server_custom")] = server_custom;
    cams[tString("smart")] = smart;
    cams[tString("mer")] = mer;
    cams[tString("all")] = all;
    cams[tString("*")] = all;

    unsigned ret=0;
    bool invert=false;
    if(cam(0) == '^') {
        invert=true;
        cam.erase(0,1);
    }
    cam += " "; //add the extra seperator, makes things easier

    int pos = 0;
    int next;
    while((next = cam.find(' ', pos)) != -1) {
        tString thiscam = cam.SubStr(pos, next - pos);
        if(cams.count(thiscam)) {
            ret |= cams[thiscam];
        } else {
            tERR_WARN(tString("Nothing known about camera type '") + thiscam + "'.");
        }
        pos = next+1;
    }
    if(invert) {
        ret = ~ret;
    }
    widget.SetCam(ret);
}

void cCockpit::ProcessWidgetCore(node cur, cWidget::Base &widget) {
    for (cur = cur.GetFirstChild(); cur; ++cur) {
        tString name = cur.GetName();
        if(name == "comment" || name == "text") continue;
        widget.Process(cur);
    }
}


//void cCockpit::RenderPlayer(float factor) {
//    if(m_FocusPlayer != 0 && m_ViewportPlayer != 0) {
//        Color(1,1,1);
//        if(m_Player->cam) {
//
//            if (m_FocusCycle && ( !m_Player->netPlayer || !m_Player->netPlayer->IsChatting()) && se_GameTime()>-2){
//                //h->Speed()>maxmeterspeed?maxmeterspeed+=10:1;
//
//                for(widget_list_t::const_iterator i=m_Widgets.begin(); i!=m_Widgets.end(); ++i)
//                {
//                    int cam = (*i)->GetCam();
//                    switch(m_Player->cam->GetCamMode()) {
//                    case CAMERA_IN:
//                    case CAMERA_SMART_IN:
//                        if(!(cam & in)) continue;
//                        break;
//                    case CAMERA_CUSTOM:
//                        if(!(cam & custom)) continue;
//                        break;
//                    case CAMERA_FREE:
//                        if(!(cam & free)) continue;
//                        break;
//                    case CAMERA_FOLLOW:
//                        if(!(cam & follow)) continue;
//                        break;
//                    case CAMERA_SMART:
//                        if(!(cam & smart)) continue;
//                        break;
//                    case CAMERA_SERVER_CUSTOM:
//                        if(!(cam & server_custom)) continue;
//                        break;
//                    case CAMERA_MER:
//                        if(!(cam & mer)) continue;
//                        break;
//                    case CAMERA_COUNT:
//                        continue; //not handled, no sense?!
//                    }
//                    if ((*i)->Active()) {
//                        if(cWidget::WithCoordinates *coordWidget = dynamic_cast<cWidget::WithCoordinates *>(&(*(*i)))) {
//                            coordWidget->SetFactor(factor);
//                        }
//                        (*i)->Render();
//                    }
//                }
//                //  bool displayfastest = true;// put into global, set via menusytem... subby to do.make sr_DISPLAYFASTESTout
//
//            }
//        }
//    }
//
//}
//void cCockpit::RenderRootwindow() {
//    if( m_Player == 0 ) return;
//    if(m_ViewportPlayer == 0) return;
//
//    sr_ResetRenderState(true);
//    glViewport (GLsizei(0),
//                GLsizei(0),
//                GLsizei(sr_screenWidth),
//                GLsizei(sr_screenWidth));
//
//    //BeginLineLoop();
//    //Color(1.,1.,1.,1.);
//    //Vertex(-.1,-.1);
//    //Vertex( .1,-.1);
//    //Vertex( .1, .1);
//    //Vertex(-.1, .1);
//    //RenderEnd();
//    for(widget_list_t::const_iterator i=m_Widgets.begin(); i!=m_Widgets.end(); ++i) {
//        if((*i)->Active()) {
//            (*i)->Render();
//        }
//    }
//}
//
//void cCockpit::RenderCycle(gCycle const &cycle) {
//    m_ViewportPlayer = m_FocusPlayer = cycle.Player();
//    if(m_FocusPlayer != 0) {
//        m_FocusCycle = dynamic_cast<gCycle *>(m_FocusPlayer->Object());
//    } else {
//        m_FocusCycle = 0;
//    }
//    //if( m_Player == 0 ) return;
//    if(m_ViewportPlayer == 0) return;
//
//    bool gl_depth_test = glIsEnabled(GL_DEPTH_TEST);
//    glDisable(GL_DEPTH_TEST);
//
//    for(widget_list_t::const_iterator i=m_Widgets.begin(); i!=m_Widgets.end(); ++i) {
//        if((*i)->Active()) {
//            (*i)->Render();
//        }
//    }
//
//    if(gl_depth_test) {
//        glEnable(GL_DEPTH_TEST);
//    }
//}

// *******************************************************************************
// 3D fork: the "cabina" HUD. A speed dial at the bottom centre (its arc is the
// rubber meter) with the jump nitro and the brakes as thinner arcs beside it,
// the score at the top centre and a round radar at the top right, fixed like
// the classic map unless HUD_3D_RADAR_ROTATE makes it turn with the player.
// HUD_3D 0 brings back the cockpit file's widgets.
// *******************************************************************************

bool sg_hud3D = true;
static tConfItem<bool> sg_hud3DConf( "HUD_3D", sg_hud3D );
bool sg_hud3DInfo = false;
static tConfItem<bool> sg_hud3DInfoConf( "HUD_3D_INFO", sg_hud3DInfo );
static REAL sg_hud3DRadarRange = 90;
static tConfItem<REAL> sg_hud3DRadarRangeConf( "HUD_3D_RADAR_RANGE", sg_hud3DRadarRange );
bool sg_hud3DRadarRotate = false;
static tConfItem<bool> sg_hud3DRadarRotateConf( "HUD_3D_RADAR_ROTATE", sg_hud3DRadarRotate );

static REAL const sg_hudPi = 3.14159265358979;

// moves angle a toward angle b the short way round, closing most of the gap
// within a few times tau seconds, so turns glide instead of jumping
static REAL hud3d_EaseAngle( REAL a, REAL b, double dt, REAL tau )
{
    REAL diff = fmod( b - a, 2 * sg_hudPi );
    if ( diff > sg_hudPi )
    {
        diff -= 2 * sg_hudPi;
    }
    else if ( diff < -sg_hudPi )
    {
        diff += 2 * sg_hudPi;
    }
    REAL k = 1 - exp( -dt / tau );
    a += diff * k;
    if ( a > sg_hudPi )
    {
        a -= 2 * sg_hudPi;
    }
    else if ( a < -sg_hudPi )
    {
        a += 2 * sg_hudPi;
    }
    return a;
}

// a band of a ring between angles a0 and a1 (radians, either order)
static void hud3d_Arc( REAL cx, REAL cy, REAL r0, REAL r1, REAL a0, REAL a1 )
{
    int segments = 2 + static_cast< int >( fabs( a1 - a0 ) * 12 );
    glBegin( GL_TRIANGLE_STRIP );
    for ( int i = 0; i <= segments; ++i )
    {
        REAL a = a0 + ( a1 - a0 ) * i / segments;
        REAL c = cos( a ), s = sin( a );
        glVertex2f( cx + r0 * c, cy + r0 * s );
        glVertex2f( cx + r1 * c, cy + r1 * s );
    }
    glEnd();
}

static void hud3d_Disc( REAL cx, REAL cy, REAL r )
{
    glBegin( GL_TRIANGLE_FAN );
    glVertex2f( cx, cy );
    for ( int i = 0; i <= 40; ++i )
    {
        REAL a = 2 * sg_hudPi * i / 40;
        glVertex2f( cx + r * cos( a ), cy + r * sin( a ) );
    }
    glEnd();
}

static void hud3d_Circle( REAL cx, REAL cy, REAL r )
{
    glBegin( GL_LINE_LOOP );
    for ( int i = 0; i < 40; ++i )
    {
        REAL a = 2 * sg_hudPi * i / 40;
        glVertex2f( cx + r * cos( a ), cy + r * sin( a ) );
    }
    glEnd();
}

// clips the segment p-q to the circle of radius r around the origin; false if nothing is left
static bool hud3d_ClipSegment( eCoord & p, eCoord & q, REAL r )
{
    eCoord d = q - p;
    REAL a = d.x * d.x + d.y * d.y;
    REAL b = 2 * ( p.x * d.x + p.y * d.y );
    REAL c = p.x * p.x + p.y * p.y - r * r;
    if ( a < 1E-12 )
    {
        return c <= 0;
    }
    REAL disc = b * b - 4 * a * c;
    if ( disc <= 0 )
    {
        return false;
    }
    REAL root = sqrt( disc );
    REAL t0 = ( -b - root ) / ( 2 * a ), t1 = ( -b + root ) / ( 2 * a );
    if ( t0 < 0 ) t0 = 0;
    if ( t1 > 1 ) t1 = 1;
    if ( t0 >= t1 )
    {
        return false;
    }
    eCoord p0 = p;
    p = p0 + d * t0;
    q = p0 + d * t1;
    return true;
}

// clips a polygon to the circle of radius r around the origin (approximated by a 32-gon)
static void hud3d_ClipPolygon( std::vector< eCoord > & poly, REAL r )
{
    int const sides = 32;
    for ( int k = 0; k < sides && poly.size() > 0; ++k )
    {
        REAL a = 2 * sg_hudPi * ( k + .5 ) / sides;
        eCoord n( cos( a ), sin( a ) );
        REAL limit = r * cos( sg_hudPi / sides );
        std::vector< eCoord > out;
        for ( size_t i = 0; i < poly.size(); ++i )
        {
            eCoord const & p = poly[i];
            eCoord const & q = poly[ ( i + 1 ) % poly.size() ];
            REAL dp = p.x * n.x + p.y * n.y - limit;
            REAL dq = q.x * n.x + q.y * n.y - limit;
            if ( dp <= 0 )
            {
                out.push_back( p );
            }
            if ( ( dp < 0 ) != ( dq < 0 ) && dp != dq )
            {
                out.push_back( p + ( q - p ) * ( dp / ( dp - dq ) ) );
            }
        }
        poly.swap( out );
    }
}

static void hud3d_Color( gRealColor const & color, REAL alpha )
{
    glColor4f( color.r_, color.g_, color.b_, alpha );
}

// a number as text in a given color code
static tString hud3d_Colored( char const * color, int value )
{
    std::ostringstream s;
    s << color << value << "0xffffff";
    return tString( s.str().c_str() );
}


// HUD coordinates of a window pixel, through the current (HUD) matrices
static void hud3d_FromPixel( double px, double py, REAL & x, REAL & y )
{
    GLdouble model[16], proj[16], ox, oy, oz;
    GLint vp[4];
    glGetDoublev( GL_MODELVIEW_MATRIX, model );
    glGetDoublev( GL_PROJECTION_MATRIX, proj );
    glGetIntegerv( GL_VIEWPORT, vp );
    gluUnProject( px, py, 0, model, proj, vp, &ox, &oy, &oz );
    x = ox;
    y = oy;
}

// a filled triangle pointing along angle
static void hud3d_Triangle( REAL x, REAL y, REAL size, REAL angle )
{
    glDisable( GL_TEXTURE_2D );
    REAL c = cos( angle ), s = sin( angle );
    glBegin( GL_TRIANGLES );
    glVertex2f( x + size * c, y + size * s );
    glVertex2f( x - size * .6 * c - size * .7 * s, y - size * .6 * s + size * .7 * c );
    glVertex2f( x - size * .6 * c + size * .7 * s, y - size * .6 * s - size * .7 * c );
    glEnd();
}

void cCockpit::RenderEnemyArrows3D( REAL top )
{
    gCycle * cycle = m_FocusCycle;
    if ( !cycle || !cycle->Alive() || !m_Player || !m_Player->cam || eTerrain::Current().IsFlat() )
    {
        return;
    }
    eCamera * cam = m_Player->cam;
    REAL const bottom = -1, cy = ( top + bottom ) / 2;
    // on the screen: everything inside this box gets a mark over it
    REAL const boxX = .9, boxY = ( top - bottom ) / 2 * .82;
    // off it: arrows ride an oval that keeps clear of the radar and the dial
    REAL const ovalX = .8, ovalUp = ( top - cy ) * .62, ovalDown = ( cy - bottom ) * .5;

    struct Arrow { REAL a, alpha, dist, dz; gRealColor color; int count; };
    std::vector< Arrow > arrows;
    struct Mark { REAL x, y, alpha, dist; gRealColor color; int count; };
    std::vector< Mark > marks;

    for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
    {
        gCycle * other = dynamic_cast< gCycle * >( se_PlayerNetIDs( i )->Object() );
        if ( !sg_IsEnemy3D( cycle, other ) )
        {
            continue;
        }
        eCoord p = other->Position();
        REAL dz = other->Z3D() - cycle->Z3D();
        REAL flat = ( p - cycle->Position() ).Norm();
        REAL dist = sqrt( flat * flat + dz * dz );
        REAL alpha = sg_EnemyArrowsAlpha3D( dist );
        if ( alpha <= 0 )
        {
            continue;
        }

        double px, py;
        bool front = cam->ProjectToScreen3D( p.x, p.y, other->Z3D() + 1.6, px, py );
        REAL x, y;
        hud3d_FromPixel( px, py, x, y );
        if ( front && fabs( x ) < boxX && fabs( y - cy ) < boxY )
        {
            // on the screen, maybe behind something: a mark over it with the distance;
            // enemies close together on the screen share one
            bool merged = false;
            for ( auto & m: marks )
            {
                if ( fabs( m.x - x ) < .09 && fabs( m.y - y ) < .06 )
                {
                    m.count++;
                    m.alpha = alpha > m.alpha ? alpha : m.alpha;
                    if ( dist < m.dist )
                    {
                        m.x = x; m.y = y; m.dist = dist; m.color = other->color_;
                    }
                    merged = true;
                    break;
                }
            }
            if ( !merged )
            {
                Mark mark = { x, y, alpha, dist, other->color_, 1 };
                marks.push_back( mark );
            }
            continue;
        }

        // off the screen: which way, as seen from the middle; behind you, low on that side
        REAL dx = x, dy = y - cy;
        if ( !front )
        {
            dy = -fabs( dy ) - fabs( dx ) * .3;
        }
        REAL oy = dy > 0 ? ovalUp : ovalDown;
        Arrow arrow = { REAL( atan2( dy / oy, dx / ovalX ) ), alpha, dist, dz, other->color_, 1 };
        arrows.push_back( arrow );
    }

    for ( auto const & m: marks )
    {
        hud3d_Color( m.color, .95 * m.alpha );
        hud3d_Triangle( m.x, m.y + .035, .035, -sg_hudPi / 2 );
        if ( m.alpha > .5 )
        {
            tString text( "0xffffff" );
            if ( m.count > 1 )
            {
                text << "(" << m.count << ") ";
            }
            text << static_cast< int >( m.dist + .5 ) << " m";
            DisplayText( m.x, m.y + .1, .04, text.c_str(), sr_fontCockpit, 0 );
        }
    }

    // enemies in nearly the same direction share one arrow, labelled with the nearest
    std::sort( arrows.begin(), arrows.end(), []( Arrow const & a, Arrow const & b ) { return a.a < b.a; } );
    std::vector< Arrow > groups;
    for ( auto const & arrow: arrows )
    {
        if ( !groups.empty() && arrow.a - groups.back().a < .14 )
        {
            Arrow & g = groups.back();
            g.count += arrow.count;
            g.alpha = arrow.alpha > g.alpha ? arrow.alpha : g.alpha;
            if ( arrow.dist < g.dist )
            {
                g.dist = arrow.dist; g.dz = arrow.dz; g.color = arrow.color;
            }
            continue;
        }
        groups.push_back( arrow );
    }
    if ( groups.size() > 1 && groups.front().a + 2 * sg_hudPi - groups.back().a < .14 )
    {
        // (the angle wraps around on the left)
        Arrow & g = groups.front(), & h = groups.back();
        g.count += h.count;
        g.alpha = h.alpha > g.alpha ? h.alpha : g.alpha;
        if ( h.dist < g.dist )
        {
            g.dist = h.dist; g.dz = h.dz; g.color = h.color;
        }
        groups.pop_back();
    }

    for ( auto const & g: groups )
    {
        REAL oy = sin( g.a ) > 0 ? ovalUp : ovalDown;
        REAL ax = ovalX * cos( g.a ), ay = cy + oy * sin( g.a );
        REAL ang = atan2( oy * sin( g.a ), ovalX * cos( g.a ) );
        glColor4f( 0, 0, 0, .7 * g.alpha );
        hud3d_Triangle( ax, ay, .07, ang );
        hud3d_Color( g.color, .95 * g.alpha );
        hud3d_Triangle( ax, ay, .055, ang );

        REAL tx = ax - cos( ang ) * .11, ty = ay - sin( ang ) * .09 - .015;
        if ( g.alpha > .5 )
        {
            tString text( "0xffffff" );
            if ( g.count > 1 )
            {
                text << "(" << g.count << ") ";
            }
            text << static_cast< int >( g.dist + .5 ) << " m";
            DisplayText( tx, ty, .04, text.c_str(), sr_fontCockpit, 0 );
        }
        if ( fabs( g.dz ) > 1.5 )
        {
            // on another floor
            hud3d_Color( g.color, .95 * g.alpha );
            hud3d_Triangle( tx, ty + ( g.dz > 0 ? .055 : -.04 ), .022, g.dz > 0 ? sg_hudPi / 2 : -sg_hudPi / 2 );
        }
    }
}

// short news below the score, and light in the same color at the edge it comes from
static void hud3d_Notices( REAL top )
{
    std::vector< gFeel3D::Shown > const notices = gFeel3D::Notices();
    if ( notices.empty() )
    {
        return;
    }
    glDisable( GL_TEXTURE_2D );
    glDisable( GL_DEPTH_TEST );
    glEnable( GL_BLEND );
    glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
    REAL rgb[3];
    gFeel3D::Shown const & newest = notices.front();
    gFeel3D::Color( newest.kind, rgb );
    glBegin( GL_QUADS );
    for ( int side = -1; side <= 1; side += 2 )
    {
        if ( newest.side == side )
        {
            continue; // 1 is left
        }
        glColor4f( rgb[0], rgb[1], rgb[2], .5 * newest.alpha );
        glVertex2f( side, -1 );
        glVertex2f( side, top );
        glColor4f( rgb[0], rgb[1], rgb[2], 0 );
        glVertex2f( side * .9, top );
        glVertex2f( side * .9, -1 );
    }
    glEnd();

    REAL y = top - .155, size = .056;
    for ( gFeel3D::Shown const & notice: notices )
    {
        gFeel3D::Color( notice.kind, rgb );
        glDisable( GL_TEXTURE_2D );
        REAL const w = rTextField::GetTextLength( notice.text, size, true ) * .5 + .03, h = size * .8;
        glBegin( GL_QUADS );
        glColor4f( 0, .02, .06, .7 * notice.alpha );
        glVertex2f( -w, y - h );
        glVertex2f( w, y - h );
        glVertex2f( w, y + h );
        glVertex2f( -w, y + h );
        glColor4f( rgb[0], rgb[1], rgb[2], notice.alpha );
        glVertex2f( -w, y - h );
        glVertex2f( w, y - h );
        glVertex2f( w, y - h + .008 );
        glVertex2f( -w, y - h + .008 );
        glEnd();
        rTextField::SetDefaultColor( tColor( .5 + .5 * rgb[0], .5 + .5 * rgb[1], .5 + .5 * rgb[2] ) );
        rTextField::SetBlendColor( tColor( 1, 1, 1, notice.alpha ) );
        DisplayText( 0, y, size, notice.text.c_str(), sr_fontCockpit, 0 );
        rTextField::SetDefaultColor( tColor( 1, 1, 1 ) );
        rTextField::SetBlendColor( tColor( 1, 1, 1, 1 ) );
        y -= size * 1.9;
        size = .044;
    }
}

void cCockpit::RenderCabina3D( REAL top )
{
    gCycle * cycle = m_FocusCycle;
    if ( !cycle )
    {
        return;
    }

    glDisable( GL_TEXTURE_2D );
    glDisable( GL_DEPTH_TEST );
    glEnable( GL_BLEND );
    glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );

    // ---------- the dial ----------
    REAL const cx = 0, cy = se_focus3D ? -.86 : -.775;
    REAL const r0 = .112, r1 = .14;        // rubber arc
    REAL const s0 = .152, s1 = .168;       // nitro and brake arcs
    REAL const aStart = 1.25 * sg_hudPi, aEnd = -.25 * sg_hudPi;

    REAL rubber = 0;
    if ( sg_rubberCycle > 0 )
    {
        rubber = cycle->GetRubber() / sg_rubberCycle;
    }
    if ( rubber < 0 ) rubber = 0;
    if ( rubber > 1 ) rubber = 1;
    bool showNitro = sg_CycleJumpEnabled() && !eTerrain::Current().IsFlat();

    if ( se_focus3D )
    {
        // the calm view: small, around the cycle; what is low, in use or in danger lights up
        auto gauge = [&]( REAL from, REAL to, REAL part, REAL r, REAL g, REAL b, bool lit )
        {
            part = std::max( REAL( 0 ), std::min( REAL( 1 ), part ) );
            glColor4f( 1, 1, 1, .1 );
            hud3d_Arc( cx, cy, .109, .117, from, to );
            glColor4f( r, g, b, lit ? .95 : .38 );
            hud3d_Arc( cx, cy, .109, .117, from, from + ( to - from ) * part );
        };
        if ( showNitro )
        {
            REAL const nitro = cycle->NitroFraction3D();
            gauge( 1.3 * sg_hudPi, .8 * sg_hudPi, nitro, 1, .6, .2, nitro < .3 || cycle->Boosting3D() );
        }
        REAL const brakes = cycle->GetBrakingReservoir();
        gauge( -.3 * sg_hudPi, .2 * sg_hudPi, brakes, .4, 1, .5, brakes < .5 );
        if ( rubber > .12 )
        {
            glColor4f( 1, 1 - rubber * .75, .3 * ( 1 - rubber ), .95 );
            hud3d_Arc( cx, cy, .088, .1, aStart, aStart + ( aEnd - aStart ) * rubber );
        }
        std::ostringstream s;
        s << "0xaab4c0" << static_cast< int >( cycle->Speed() + .5 );
        DisplayText( cx + .15, cy - .02, .06, s.str().c_str(), sr_fontCockpit, -1 );
    }
    else
    {
        // dark plate behind the dial so it reads on any background
        glColor4f( 0, .02, .06, .45 );
        hud3d_Disc( cx, cy, .182 );

        // rubber: the main arc fills up as rubber gets used, white to yellow to red
        glColor4f( 1, 1, 1, .15 );
        hud3d_Arc( cx, cy, r0, r1, aStart, aEnd );
        if ( rubber > 0 )
        {
            REAL r = 1, g = 1, b = 1;
            if ( rubber < .5 )
            {
                b = 1 - 2 * rubber;
            }
            else
            {
                g = 1 - ( rubber - .5 ) * 1.6;
                b = 0;
            }
            glColor4f( r, g, b, .9 );
            hud3d_Arc( cx, cy, r0, r1, aStart, aStart + ( aEnd - aStart ) * rubber );
        }

        // nitro on the left, orange, filling upwards; only where cycles can jump
        REAL const nBottom = 1.3 * sg_hudPi, nTop = .8 * sg_hudPi;
        if ( showNitro )
        {
            REAL nitro = cycle->NitroFraction3D();
            if ( nitro < 0 ) nitro = 0;
            if ( nitro > 1 ) nitro = 1;
            glColor4f( 1, .55, .1, .2 );
            hud3d_Arc( cx, cy, s0, s1, nBottom, nTop );
            glColor4f( 1, .55, .1, .95 );
            hud3d_Arc( cx, cy, s0, s1, nBottom, nBottom + ( nTop - nBottom ) * nitro );
            // marks between the three jumps
            glColor4f( 0, 0, 0, .8 );
            glLineWidth( 2 );
            glBegin( GL_LINES );
            for ( int i = 1; i < 3; ++i )
            {
                REAL a = nBottom + ( nTop - nBottom ) * i / 3;
                glVertex2f( cx + ( s0 - .004 ) * cos( a ), cy + ( s0 - .004 ) * sin( a ) );
                glVertex2f( cx + ( s1 + .004 ) * cos( a ), cy + ( s1 + .004 ) * sin( a ) );
            }
            glEnd();
            glLineWidth( 1 );
        }

        // brakes on the right, green, filling upwards
        {
            REAL brakes = cycle->GetBrakingReservoir();
            if ( brakes < 0 ) brakes = 0;
            if ( brakes > 1 ) brakes = 1;
            REAL const bBottom = -.3 * sg_hudPi, bTop = .2 * sg_hudPi;
            glColor4f( .2, 1, .35, .2 );
            hud3d_Arc( cx, cy, s0, s1, bBottom, bTop );
            glColor4f( .2, 1, .35, .95 );
            hud3d_Arc( cx, cy, s0, s1, bBottom, bBottom + ( bTop - bBottom ) * brakes );
        }

        // speed in big digits, with labels
        {
            std::ostringstream s;
            s << static_cast< int >( cycle->Speed() + .5 );
            DisplayText( cx, cy + .022, .1, s.str().c_str(), sr_fontCockpit, 0 );
            DisplayText( cx, cy - .048, .03, tString( tOutput( "$hud3d_speed" ) ).c_str(), sr_fontCockpit, 0 );
            tString rubberLabel( "0xddddff" );
            rubberLabel << tOutput( "$hud3d_rubber" );
            DisplayText( cx, cy - .12, .034, rubberLabel.c_str(), sr_fontCockpit, 0 );
            if ( showNitro )
            {
                tString label( "0xffa030" );
                label << tOutput( "$hud3d_nitro" );
                DisplayText( cx - .185, cy - .15, .036, label.c_str(), sr_fontCockpit, 1 );
            }
            tString label( "0x40ff60" );
            label << tOutput( "$hud3d_brake" );
            DisplayText( cx + .185, cy - .15, .036, label.c_str(), sr_fontCockpit, -1 );
        }
    }

    // upside down under a deck: a violet ring around the dial runs out with the time
    // left before the cycle falls, and the seconds stand above the dial
    if ( cycle->Alive() && cycle->Inverted3D() && cycle->InvertSeconds3D() > 0 )
    {
        REAL left = cycle->InvertLeft3D();
        REAL f = left / cycle->InvertSeconds3D();
        if ( f < 0 ) f = 0;
        if ( f > 1 ) f = 1;
        bool hurry = left < 1.5 && fmod( se_GameTime() * 6, 1 ) < .5;
        glColor4f( .75, .5, 1, .2 );
        hud3d_Arc( cx, cy, .19, .2, .5 * sg_hudPi, 2.5 * sg_hudPi );
        glColor4f( .82, .6, 1, hurry ? .45 : .95 );
        hud3d_Arc( cx, cy, .19, .2, .5 * sg_hudPi, .5 * sg_hudPi + 2 * sg_hudPi * f );
        tOutput text;
        text.SetTemplateParameter( 1, static_cast< int >( left * 10 ) / 10.0 );
        text << "$hud3d_upside_down";
        tString label( "0xd09aff" );
        label << text;
        DisplayText( cx, cy + .235, .045, label.c_str(), sr_fontCockpit, 0 );
    }

    // ---------- the score, top centre (the teams are on the rim of the radar) ----------
    {
        ePlayerNetID * me = GetCurrentOrFocusedPlayer();
        int mine = me ? me->TotalScore() : 0;
        int best = 0;
        for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
        {
            ePlayerNetID * p = se_PlayerNetIDs( i );
            if ( p != me && p->Score() > best )
            {
                best = p->Score();
            }
        }
        char const * mineColor = mine > best ? "0x60ff80" : ( mine == best ? "0xffd060" : "0xffffff" );
        tOutput score;
        int const units = gCity3D::Units();
        if ( units >= 0 )
        {
            // points are money here; it flashes when there is more of it
            static int last = -1;
            static double since = 0;
            double const now = tSysTimeFloat();
            if ( units != last )
            {
                since = last >= 0 && units > last ? now : 0;
                last = units;
            }
            score.SetTemplateParameter( 1, hud3d_Colored( now - since < 1.5 && fmod( now * 5, 1 ) < .6 ? "0xffffff" : "0xffd060", units ) );
            score << "$city3d_units";
        }
        else
        {
            score.SetTemplateParameter( 1, hud3d_Colored( mineColor, mine ) );
            score.SetTemplateParameter( 2, best );
            score << "$hud3d_score";
        }
        tString text( score );

        glDisable( GL_TEXTURE_2D );
        glColor4f( 0, .02, .06, .45 );
        REAL w = rTextField::GetTextLength( text, .05, true ) * .5 + .03;
        glBegin( GL_QUADS );
        glVertex2f( -w, top - .1 );
        glVertex2f( w, top - .1 );
        glVertex2f( w, top - .015 );
        glVertex2f( -w, top - .015 );
        glEnd();
        DisplayText( 0, top - .058, .05, text.c_str(), sr_fontCockpit, 0 );
    }

    // ---------- the radar, top right ----------
    {
        REAL const rad = .2;
        REAL const rx = 1 - rad - .03, ry = top - rad - .03;
        REAL range = sg_hud3DRadarRange > 10 ? sg_hud3DRadarRange : 10;
        REAL scale = rad / range;

        eCoord center = cycle->Position();

        // which way is up on the radar: by default the direction the player
        // started the round in, fixed like the classic map; with
        // HUD_3D_RADAR_ROTATE the radar follows the player, easing into each
        // turn instead of snapping. The arrow eases into turns as well.
        auto heading = []( eCoord const & d, REAL fallback )
        {
            return ( fabs( d.x ) + fabs( d.y ) > 1E-6 ) ? REAL( atan2( d.y, d.x ) ) : fallback;
        };
        REAL facing = heading( cycle->Direction(), sg_hudPi * .5 );
        REAL target = sg_hud3DRadarRotate ? facing : heading( cycle->SpawnDirection(), facing );
        double now = tSysTimeFloat();
        double dt = now - m_radarTime;
        if ( m_radarCycle != cycle || dt < 0 || dt > 1 )
        {
            m_radarCycle = cycle;
            m_radarUp = target;
            m_radarArrow = facing;
        }
        else
        {
            m_radarUp = hud3d_EaseAngle( m_radarUp, target, dt, .3 );
            m_radarArrow = hud3d_EaseAngle( m_radarArrow, facing, dt, .08 );
        }
        m_radarTime = now;

        eCoord up( cos( m_radarUp ), sin( m_radarUp ) );
        eCoord right( up.y, -up.x );
        auto local = [&]( eCoord const & p )
        {
            eCoord d = p - center;
            return eCoord( ( d.x * right.x + d.y * right.y ) * scale, ( d.x * up.x + d.y * up.y ) * scale );
        };

        glDisable( GL_TEXTURE_2D );
        glColor4f( 0, .02, .06, .6 );
        hud3d_Disc( rx, ry, rad );

        glPushMatrix();
        glTranslatef( rx, ry, 0 );

        // buildings: solid, so everything dark is street
        bool const city = gCityLook::Shown();
        if ( city )
        {
            REAL rgb[3];
            gCityLook::MapColor( rgb );
            if ( se_focus3D )
            {
                REAL const grey = ( rgb[0] + rgb[1] + rgb[2] ) / 3;
                for ( REAL & c: rgb )
                {
                    c = .34 * grey + .1 * c;
                }
            }
            glColor4f( rgb[0], rgb[1], rgb[2], .9 );
            std::vector< eCoord > const & blocks = gCityLook::Blocks();
            for ( size_t i = 0; i + 1 < blocks.size(); i += 2 )
            {
                eCoord const a = blocks[i], b = blocks[ i + 1 ];
                std::vector< eCoord > poly = { local( a ), local( eCoord( b.x, a.y ) ), local( b ), local( eCoord( a.x, b.y ) ) };
                hud3d_ClipPolygon( poly, rad );
                if ( poly.size() < 3 )
                {
                    continue;
                }
                glBegin( GL_TRIANGLE_FAN );
                for ( auto const & p: poly )
                {
                    glVertex2f( p.x, p.y );
                }
                glEnd();
            }
        }

        // raised surfaces, filled in their height color; in the city without outlines, there
        // are a lot of them
        eTerrain const & terrain = eTerrain::Current();
        for ( int i = 0; i < terrain.SurfaceCount(); ++i )
        {
            eTerrainSurface const & surface = terrain.Surface( i );
            std::vector< eCoord > const & polygon = surface.Polygon();
            if ( polygon.size() < 3 )
            {
                continue;
            }
            REAL height = 0;
            std::vector< eCoord > poly;
            for ( auto const & p: polygon )
            {
                height += surface.PlaneHeight( p );
                poly.push_back( local( p ) );
            }
            height /= polygon.size();
            hud3d_ClipPolygon( poly, rad );
            if ( poly.size() < 3 )
            {
                continue;
            }
            REAL r, g, b;
            se_SurfaceColor3D( height, r, g, b );
            glColor4f( r, g, b, city ? se_focus3D ? .35 : .5 : .45 );
            glBegin( GL_TRIANGLE_FAN );
            for ( auto const & p: poly )
            {
                glVertex2f( p.x, p.y );
            }
            glEnd();
            if ( city )
            {
                continue;
            }
            glColor4f( r, g, b, .9 );
            glBegin( GL_LINE_LOOP );
            for ( auto const & p: poly )
            {
                glVertex2f( p.x, p.y );
            }
            glEnd();
        }

        // pads in the city, small diamonds in their color
        if ( city )
        {
            glBegin( GL_TRIANGLES );
            for ( auto const & pad: gCityLook::Pads() )
            {
                eCoord const p = local( pad.first );
                if ( p.x * p.x + p.y * p.y > rad * rad * .85 )
                {
                    continue;
                }
                REAL rgb[3];
                gCityLook::PadColor( pad.second, rgb );
                for ( int k = 0; k < 2; ++k )
                {
                    REAL const r = k ? .009 : .013;
                    glColor4f( rgb[0] * k, rgb[1] * k, rgb[2] * k, .95 );
                    glVertex2f( p.x - r, p.y ); glVertex2f( p.x, p.y - r ); glVertex2f( p.x + r, p.y );
                    glVertex2f( p.x - r, p.y ); glVertex2f( p.x + r, p.y ); glVertex2f( p.x, p.y + r );
                }
            }
            glEnd();
        }

        // arena border and light trails
        glBegin( GL_LINES );
        glColor4f( 1, 1, 1, .55 );
        for ( int i = se_rimWalls.Len() - 1; i >= 0; --i )
        {
            eWallRim * wall = se_rimWalls[i];
            gWallRim const * building = city ? dynamic_cast< gWallRim const * >( wall ) : 0;
            if ( building && building->CityCell() >= 0 )
            {
                continue;
            }
            eCoord p = local( wall->EndPoint( 0 ) ), q = local( wall->EndPoint( 1 ) );
            if ( hud3d_ClipSegment( p, q, rad ) )
            {
                glVertex2f( p.x, p.y );
                glVertex2f( q.x, q.y );
            }
        }
        tList< gNetPlayerWall > * lists[2] = { &sg_netPlayerWalls, &sg_netPlayerWallsGridded };
        for ( auto list: lists )
        {
            for ( int i = list->Len() - 1; i >= 0; --i )
            {
                gNetPlayerWall * wall = ( *list )[i];
                gCycle * owner = wall->Cycle();
                if ( !owner || !owner->Alive() )
                {
                    continue;
                }
                eCoord p = local( wall->EndPoint( 0 ) ), q = local( wall->EndPoint( 1 ) );
                if ( hud3d_ClipSegment( p, q, rad ) )
                {
                    hud3d_Color( owner->color_, .85 );
                    glVertex2f( p.x, p.y );
                    glVertex2f( q.x, q.y );
                }
            }
        }
        glEnd();

        // other cycles as dots; ones out of range sit on the edge, fainter
        for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
        {
            gCycle * other = dynamic_cast< gCycle * >( se_PlayerNetIDs( i )->Object() );
            if ( !other || other == cycle || !other->Alive() )
            {
                continue;
            }
            eCoord p = local( other->Position() );
            REAL d = sqrt( p.x * p.x + p.y * p.y );
            REAL alpha = 1, size = .013;
            if ( d > rad * .92 )
            {
                p = p * ( rad * .92 / d );
                alpha = .55;
                size = .009;
            }
            glColor4f( 0, 0, 0, alpha );
            hud3d_Disc( p.x, p.y, size + .004 );
            hud3d_Color( other->color_, alpha );
            hud3d_Disc( p.x, p.y, size );
        }

        // the player: an arrow in the middle, pointing where the player goes
        glPushMatrix();
        glRotatef( ( m_radarArrow - m_radarUp ) * 180 / sg_hudPi, 0, 0, 1 );
        glColor4f( 0, 0, 0, .9 );
        glBegin( GL_TRIANGLES );
        glVertex2f( 0, .036 ); glVertex2f( -.024, -.026 ); glVertex2f( .024, -.026 );
        glEnd();
        hud3d_Color( cycle->color_, 1 );
        glBegin( GL_TRIANGLES );
        glVertex2f( 0, .028 ); glVertex2f( -.017, -.02 ); glVertex2f( 0, -.008 );
        glVertex2f( 0, .028 ); glVertex2f( 0, -.008 ); glVertex2f( .017, -.02 );
        glEnd();
        glPopMatrix();

        glPopMatrix();

        glColor4f( .6, .8, 1, .7 );
        glLineWidth( 1.5 );
        hud3d_Circle( rx, ry, rad );
        glLineWidth( 1 );

        // ---------- the teams, on the lower rim of the radar ----------
        // one segment per player: your team on the left (you first), the rivals on
        // the right, both filling towards the bottom; bright while alive, dim once
        // out. Below them, how many of each side are still alive.
        {
            // your own team, also while you watch someone else after dying
            ePlayerNetID * me = m_Player && m_Player->netPlayer ? static_cast< ePlayerNetID * >( m_Player->netPlayer ) : GetCurrentOrFocusedPlayer();
            eTeam * myTeam = me ? me->CurrentTeam() : 0;
            struct Mark { REAL r, g, b; bool alive; };
            std::vector< Mark > mine, rivals;
            auto alive = []( ePlayerNetID * p )
            {
                return p->Object() && p->Object()->Alive();
            };
            auto mark = [&]( ePlayerNetID * p )
            {
                eTeam * team = p->CurrentTeam();
                Mark m;
                m.r = team ? team->R() / 15.0 : .8;
                m.g = team ? team->G() / 15.0 : .8;
                m.b = team ? team->B() / 15.0 : .8;
                m.alive = alive( p );
                return m;
            };
            if ( me && myTeam )
            {
                mine.push_back( mark( me ) );
            }
            for ( int i = 0; i < se_PlayerNetIDs.Len(); ++i )
            {
                ePlayerNetID * p = se_PlayerNetIDs( i );
                if ( p == me || !p->CurrentTeam() )
                {
                    continue;
                }
                ( p->CurrentTeam() == myTeam ? mine : rivals ).push_back( mark( p ) );
            }

            REAL const r0 = rad + .012, r1 = rad + .026;
            auto side = [&]( std::vector< Mark > const & marks, REAL from, REAL towards )
            {
                // from the side of the radar towards its bottom; up to three players get
                // full sized segments, more share the same arc
                size_t n = marks.size();
                if ( n == 0 )
                {
                    return;
                }
                REAL span = towards - from;
                REAL step = span / ( n < 3 ? 3 : n );
                for ( size_t k = 0; k < n; ++k )
                {
                    REAL a = from + step * ( k + .5 );
                    REAL half = fabs( step ) * .38;
                    Mark const & m = marks[k];
                    if ( m.alive )
                    {
                        glColor4f( m.r, m.g, m.b, .95 );
                    }
                    else
                    {
                        glColor4f( m.r * .45, m.g * .45, m.b * .45, .55 );
                    }
                    hud3d_Arc( rx, ry, r0, r1, a - half, a + half );
                }
            };
            REAL const degree = sg_hudPi / 180;
            side( mine, 200 * degree, 266 * degree );     // left, down to the bottom
            side( rivals, 340 * degree, 274 * degree );   // right, down to the bottom

            auto count = []( std::vector< Mark > const & marks )
            {
                int n = 0;
                for ( auto const & m: marks ) n += m.alive ? 1 : 0;
                return n;
            };
            auto hex = []( Mark const & m )
            {
                char code[16];
                snprintf( code, sizeof( code ), "0x%02x%02x%02x",
                          static_cast< int >( 100 + 155 * m.r ), static_cast< int >( 100 + 155 * m.g ), static_cast< int >( 100 + 155 * m.b ) );
                return std::string( code );
            };
            REAL const ny = ry - rad - .062;
            if ( !mine.empty() )
            {
                DisplayText( rx - .1, ny, .058, hud3d_Colored( hex( mine[0] ).c_str(), count( mine ) ).c_str(), sr_fontCockpit, 0 );
            }
            if ( !rivals.empty() )
            {
                DisplayText( rx, ny - .003, .03, "0x8890a0vs", sr_fontCockpit, 0 );
                DisplayText( rx + .1, ny, .058, hud3d_Colored( hex( rivals[0] ).c_str(), count( rivals ) ).c_str(), sr_fontCockpit, 0 );
            }
        }
    }

    // ---------- technical details, only on request ----------
    if ( sg_hud3DInfo )
    {
        tOutput info;
        info.SetTemplateParameter( 1, se_FPS() );
        info.SetTemplateParameter( 2, m_ViewportPlayer ? static_cast< int >( m_ViewportPlayer->ping * 1000 ) : 0 );
        info.SetTemplateParameter( 3, stc_fastestNameRound );
        info.SetTemplateParameter( 4, static_cast< int >( stc_fastestSpeedRound + .5 ) );
        {
            time_t rawtime;
            time( &rawtime );
            struct tm * now = localtime( &rawtime );
            char clock[16];
            snprintf( clock, sizeof( clock ), "%02d:%02d", now->tm_hour, now->tm_min );
            info.SetTemplateParameter( 5, clock );
        }
        info << "$hud3d_info";
        DisplayText( -.97, -.97, .03, tString( info ).c_str(), sr_fontCockpit, -1 );
    }

    glEnable( GL_TEXTURE_2D );
    Color( 1, 1, 1 );
}

void cCockpit::SetCycle(gCycle const &cycle) {
    m_ViewportPlayer = m_FocusPlayer = cycle.Player();
    if(m_FocusPlayer != 0) {
        m_FocusCycle = dynamic_cast<gCycle *>(m_FocusPlayer->Object());
    } else {
        m_FocusCycle = 0;
    }
}

void cCockpit::Render() {
    switch(m_Type) {
    case VIEWPORT_ALL:
        if(m_FocusPlayer != 0 && m_ViewportPlayer != 0) {
            Color(1,1,1);
            if(m_Player->cam) {
                if ( sg_hud3D )
                {
                    hud3d_Notices( m_Top3D ); // also when the own cycle is gone
                }

                if (m_FocusCycle && ( !m_Player->netPlayer || !m_Player->netPlayer->IsChatting()) && se_GameTime()>-2){
                    //h->Speed()>maxmeterspeed?maxmeterspeed+=10:1;

                    // 3D fork: the cabina HUD replaces the widgets
                    if (sg_hud3D) {
                        RenderCabina3D(m_Top3D);
                        RenderEnemyArrows3D(m_Top3D);
                    } else
                    for(widget_list_t::const_iterator i=m_Widgets.begin(); i!=m_Widgets.end(); ++i)
                    {
                        int cam = (*i)->GetCam();
                        switch(m_Player->cam->GetCamMode()) {
                        case CAMERA_IN:
                        case CAMERA_SMART_IN:
                            if(!(cam & in)) continue;
                            break;
                        case CAMERA_CUSTOM:
                            if(!(cam & custom)) continue;
                            break;
                        case CAMERA_FREE:
                            if(!(cam & free)) continue;
                            break;
                        case CAMERA_FOLLOW:
                            if(!(cam & follow)) continue;
                            break;
                        case CAMERA_SMART:
                            if(!(cam & smart)) continue;
                            break;
                        case CAMERA_SERVER_CUSTOM:
                            if(!(cam & server_custom)) continue;
                            break;
                        case CAMERA_MER:
                            if(!(cam & mer)) continue;
                            break;
                        case CAMERA_COUNT:
                            continue; //not handled, no sense?!
                        }
                        if ((*i)->Active()) {
                            (*i)->Render();
                        }
                    }
                    //  bool displayfastest = true;// put into global, set via menusytem... subby to do.make sr_DISPLAYFASTESTout

                }
            }
        }
        break;
    case VIEWPORT_TOP:
        // 3D fork: the cabina HUD shows the clock and the technical details in one line instead
        if (sg_hud3D) break;
        sr_ResetRenderState(true);
        glViewport (GLsizei(0),
                    GLsizei(0),
                    GLsizei(sr_screenWidth),
                    GLsizei(sr_screenWidth));

        for(widget_list_t::const_iterator i=m_Widgets.begin(); i!=m_Widgets.end(); ++i) {
            if((*i)->Active()) {
                (*i)->Render();
            }
        }
        break;
    case VIEWPORT_CYCLE: {
            if(m_ViewportPlayer == 0) return;

            bool gl_depth_test = glIsEnabled(GL_DEPTH_TEST);
            glDisable(GL_DEPTH_TEST);

            for(widget_list_t::const_iterator i=m_Widgets.begin(); i!=m_Widgets.end(); ++i) {
                if((*i)->Active()) {
                    (*i)->Render();
                }
            }

            if(gl_depth_test) {
                glEnable(GL_DEPTH_TEST);
            }
        } break;
    }
}

void cCockpit::BeforeRoundProcess() {
	FOREACH_COCKPIT(i) {
		for(widget_list_t::const_iterator w=(*i)->m_Widgets.begin(); w!=(*i)->m_Widgets.end(); ++w) {
			(*w)->BeforeRoundProcess();
    	}
    }
}

void cCockpit::AfterRoundProcess() {
	FOREACH_COCKPIT(i) {
	    for(widget_list_t::iterator iter = (*i)->m_Widgets.begin(); iter != (*i)->m_Widgets.end(); ++iter) {
			(*iter)->AfterRoundProcess();
    	}
    }
}

static void display_cockpit_lucifer() {
    static cCockpit static_cockpit(cCockpit::VIEWPORT_TOP);

    sr_ResetRenderState(true);

    if (!(se_mainGameTimer &&
            se_mainGameTimer->speed > .9 &&
            se_mainGameTimer->speed < 1.1 &&
            se_mainGameTimer->IsSynced() )) return;

    rViewportConfiguration* viewportConfiguration = rViewportConfiguration::CurrentViewportConfiguration();

    for ( int viewport = viewportConfiguration->num_viewports-1; viewport >= 0; --viewport )
    {
        // get the ID of the player in the viewport
        int playerID = sr_viewportBelongsToPlayer[ viewport ];

        // get the player
        ePlayer* player = ePlayer::PlayerConfig( playerID );

        rViewport *port = viewportConfiguration->Port( viewport );
        tCoord dims = port->GetDimensions();

        // select the corrected viewport
        port->EqualAspectBottom().Select();

        cCockpit *player_cockpit;
        if(!(player_cockpit = dynamic_cast<cCockpit *>(player->cockpit.get()))) {
            player_cockpit = new cCockpit(cCockpit::VIEWPORT_ALL);
            player->cockpit = player_cockpit;
            float factor = 4./3. / (static_cast<float>(sr_screenWidth)/static_cast<float>(sr_screenHeight));
            player_cockpit->Readjust(factor * dims.y / dims.x);
        }

        player_cockpit->SetPlayer(player);
        // 3D fork: top edge of the visible area in the cockpit's square coordinates
        if (sr_screenWidth > 0 && dims.x > 0) {
            player_cockpit->m_Top3D = -1 + 2. * (sr_screenHeight * dims.y) / (sr_screenWidth * dims.x);
        }
        // delegate
        player_cockpit->Render();
    }

    static_cockpit.Render();

#if 0	// Testing ground :)
    vValue::Expr::Core::Base *test = vValue::Parser::parse(tString("10"));
    std::cerr << "test: " << test->GetValue() << std::endl;
#endif
}

static rPerFrameTask dfps(&display_cockpit_lucifer);

static uActionGlobal cockpitKey1("COCKPIT_KEY_1");
static uActionGlobal cockpitKey2("COCKPIT_KEY_2");
static uActionGlobal cockpitKey3("COCKPIT_KEY_3");
static uActionGlobal cockpitKey4("COCKPIT_KEY_4");
static uActionGlobal cockpitKey5("COCKPIT_KEY_5");
static uActionGlobalFunc ck1(&cockpitKey1, &cCockpit::ProcessKey1, true);
static uActionGlobalFunc ck2(&cockpitKey2, &cCockpit::ProcessKey2, true);
static uActionGlobalFunc ck3(&cockpitKey3, &cCockpit::ProcessKey3, true);
static uActionGlobalFunc ck4(&cockpitKey4, &cCockpit::ProcessKey4, true);
static uActionGlobalFunc ck5(&cockpitKey5, &cCockpit::ProcessKey5, true);
uActionTooltip sc_key1Tooltip(uActionTooltip::Level_Advanced, cockpitKey1, 1);

bool ProcessKey(float i, int num) {
    bool ret = false;
    FOREACH_COCKPIT(j) {
        if((*j)->HandleEvent(num, i>0)) {
            ret = true;
        }
    }
    return ret;
}

bool cCockpit::ProcessKey1(float i)
{ 
    bool ret = ProcessKey(i, 1); 
    if (!ret && i > 0 )
    {
        sc_key1Tooltip.Count(0);
    }
    return ret;
}

bool cCockpit::ProcessKey2(float i) { return ProcessKey(i, 2); }
bool cCockpit::ProcessKey3(float i) { return ProcessKey(i, 3); }
bool cCockpit::ProcessKey4(float i) { return ProcessKey(i, 4); }
bool cCockpit::ProcessKey5(float i) { return ProcessKey(i, 5); }

bool cCockpit::HandleEvent(int id, bool state) {
    if(m_EventHandlers.count(id)){
        for(std::multimap<int, cWidget::Base *>::iterator iter = m_EventHandlers.find(id); iter != m_EventHandlers.end() && iter->first == id; ++iter) {
            iter->second->HandleEvent(state, id);
        }
        return true;
    }
    return false;
}

void cCockpit::Readjust(void) {
    if(m_Type != VIEWPORT_TOP) return;
    if (sr_screenWidth == 0) return;
    float factor = 4./3. / (static_cast<float>(sr_screenWidth)/static_cast<float>(sr_screenHeight));
    //float factor = 2.;
    Readjust(factor);
}
void cCockpit::Readjust(float factor) {
    for(widget_list_t::iterator iter = m_Widgets.begin(); iter != m_Widgets.end(); ++iter) {
        if(cWidget::WithCoordinates *coordWidget = dynamic_cast<cWidget::WithCoordinates *>(&(*(*iter)))) {
            coordWidget->SetFactor(factor);
        }
    }
}

gCycle* cCockpit::GetFocusCycle(void) {
    return m_FocusCycle;
}

ePlayer *cCockpit::GetPlayer() {
    return m_Player;
}

ePlayerNetID *cCockpit::GetCurrentOrFocusedPlayer() {
    if(m_ViewportPlayer->CurrentTeam()){
        return m_ViewportPlayer;
    } else {
        return m_FocusPlayer;
    }
}
#endif
