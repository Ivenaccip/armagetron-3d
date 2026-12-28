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

#ifndef ArmageTron_CAMERA_H
#define ArmageTron_CAMERA_H

typedef enum {CAMERA_IN=0, CAMERA_CUSTOM=1, CAMERA_FREE=2, CAMERA_FOLLOW=3,
              CAMERA_SMART=4, CAMERA_MER=5, CAMERA_SERVER_CUSTOM=6,
              CAMERA_SMART_IN=7, CAMERA_COUNT=8 } eCamMode;

#include "eCoord.h"
//#include "uInput.h"
#include "rViewport.h"
#include "tLinkedList.h"
#include "tList.h"
#include "nObserver.h"

class ePlayer;
class ePlayerNetID;
class eGameObject;
class eNetGameObject;
class eCamera;
class eGrid;
class uActionCamera;
class uGlanceAction;
class uActionTooltip;

//extern REAL se_cameraRise; // how far down does the current camera look?
//extern REAL se_cameraZ;

// extern List<eCamera> se_cameras;

class eGlanceRequest : public tListItem<eGlanceRequest> {
public:
    eGlanceRequest() : tListItem<eGlanceRequest>() {}
    eCoord dir;
};

class eCamera{
protected:
    enum { GLANCE_FORWARD, GLANCE_BACK, GLANCE_RIGHT, GLANCE_LEFT, se_glances = 4 };
    static uActionCamera se_lookUp,se_lookDown,se_lookLeft,se_lookRight,
    se_moveLeft,se_moveRight,se_moveUp,se_moveDown,se_moveForward,se_moveBack,
    se_zoomIn,se_zoomOut, se_switchView;
    static uGlanceAction se_glance[se_glances];
    static uActionTooltip se_glanceLeftTooltip, se_glanceRightTooltip, se_glanceBackTooltip, se_glanceForwardTooltip, se_switchViewTooltip;

    int id;
    //  tCHECKED_PTR(eGameObject) foot;
    tCHECKED_PTR(eGrid)           grid;
    //eGameObject *center;
    nObserverPtr< ePlayerNetID>	netPlayer;
    tCHECKED_PTR(ePlayer)         localPlayer;
    // mutable nObserverPtr<eNetGameObject> center; // the game object we watch
    tJUST_CONTROLLED_PTR<eGameObject> center; // the game object we watch

    // mutable int  centerID; // the game id of the object we are watching
    //int        lastCenterID; // the game id of the object we are watching
    REAL         lastSwitch; // the last center switch
    REAL         zNear	;	 // near clipping plane
    eCamMode     mode   ;    // current view mode

    eCoord pos;       // Position
    eCoord lastPos;  // last rendered position
    eCoord dir;       // direction
    eCoord top;       // vector (top,1) is top of camera (limits views)
    REAL  z,rise;    // height above the floor and whether we look up or down
    REAL  fov;       // field of vision;

    REAL turning;   // number of turns in the last seconds
    REAL smoothTurning; //that value smoothed

    REAL distance;    // distance travelled so far
    REAL lastrendertime; // the time this was last rendered

    REAL smartcamSkewSmooth, smartcamIncamSmooth, smartcamFrontSmooth, centerSpeedSmooth;
    REAL lift3d_ = 0; //!< 3D fork: how far the camera is lifted for a jump (0..1, smoothed)
    REAL roll3d_ = 0; //!< 3D fork: how far the camera is turned over with an upside down cycle (0..1, smoothed)
    REAL rush3d_ = 0; //!< 3D fork: how far the view is opened by speed (smoothed)
    REAL auto3d_ = 1;     //!< 3D fork: automatic chase camera, 0 close behind the cycle .. 1 the usual view (smoothed)
    REAL auto3dVel_ = 0;  //!< 3D fork: how fast auto3d_ is changing
    REAL auto3dHold_ = 0; //!< 3D fork: seconds the automatic camera still waits before pulling back out
    REAL turn3dVel_ = 0;  //!< 3D fork: angular speed of the smooth camera turn
public:
    static bool & Rush3D();                    //!< 3D fork: CAMERA_RUSH_3D, the view opens with speed
    REAL Fov3D() const;                        //!< 3D fork: the field of view with that
    REAL Roll3D() const { return roll3d_; } //!< 3D fork: how far the picture is turned over (0..1)
    //! 3D fork: where the eye really is and where it looks, once turned over with an upside down cycle
    void View3D( REAL & zView, REAL & riseView, eCoord & upXY, REAL & upZ ) const;
    REAL ViewZ3D() const; //!< 3D fork: height of the eye, once turned over

    //! 3D fork: where a point of the world appeared on the screen (window pixels) in the last
    //! picture this camera drew; false if it lies behind the camera. A point behind comes out
    //! on its own side (left stays left), so arrows can point to it.
    bool ProjectToScreen3D( REAL x, REAL y, REAL z, double & px, double & py ) const;

    //! 3D fork: the game draws its own things into the world with this, for every camera,
    //! right after the world (the ring that points to the enemies)
    static void (*s_worldOverlay3D)( eCamera const & camera );
private:
    double viewModel3D_[16] = {}, viewProj3D_[16] = {}; //!< 3D fork: matrices of the last picture
    int viewport3D_[4] = {};                            //!< 3D fork: and where on the window it went
    eCoord centerDirSmooth;
    eCoord centerDirLast;
    eCoord centerPos;
    eCoord centerPosSmooth;

    tCHECKED_PTR(rViewport) vp;

    eCoord centerPosLast, centerposLast;
    REAL  userCameraControl;
    REAL  centerIncam;

    eGlanceRequest* activeGlanceRequest;
    eGlanceRequest glanceRequests[se_glances];
    eGlanceRequest* returnGlanceRequest; // request for returning back from glance

    bool renderingMain_;	// flag indicating whether the current rendering process is the main process or just a mirror effect

    bool cameraMain_;		// flag indicating whether the camera is a main camera or a widget view
    bool renderInCockpit_;	// flag indicating whether the camera is rendered in the cockpit (to disable main rendering)
    bool mirrorView_;		// flag indicating whether the rendering should be done as in a mirror

    static bool InterestingToWatch(eGameObject const * g);

    //! returns the next view direction if a glance towards targetDir is requested
    //! dir is the current view direction
    //! targetDir is the desired view direction
    //! ts is the time step
    //! note: directions are represented by unit-length vectors
    static eCoord nextDirIfGlancing(eCoord const & dir, eCoord const & targetDir, REAL ts);

    //! loads this camera configuration from a line
    void Load( std::istream & s );

    //! saves this camera configuration
    void Save( std::ostream & s ) const;
    

    void Bound( REAL dt ); //!< make sure the camera is inside the arena and has clear line of sight
    void Bound( REAL dt, eCoord & pos ); //!< make sure pos is inside the arena and has clear line of sight

    void MyInit();
public:

    bool CenterIncamOnTurn();
    bool WhobbleIncam();
    bool AutoSwitchIncam();

    bool RenderingMain() const { return renderingMain_;  }
    void SetRenderingMain( bool f ){ renderingMain_ = f; }

    bool CameraMain() const { return cameraMain_;  }
    void SetCameraMain( bool f ){ cameraMain_ = f; }

    bool RenderInCockpit() const { return renderInCockpit_;  }
    void SetRenderInCockpit( bool f ){ renderInCockpit_ = f; }

    bool MirrorView() const { return mirrorView_;  }
    void SetMirrorView( bool f ){ mirrorView_ = f; }

    REAL CameraFOV  () const {return fov;}
    void SetCameraFOV  (REAL fovNew) {fov=fovNew;}

    const ePlayerNetID* Player() const;
    const ePlayer* LocalPlayer() const;

    //! loads a camera configuration from a line
    static void LoadAny(  eGrid * grid, std::istream & s );

    //! saves all this cameras' configuration in a form that can be used from a config file
    static void SaveAll(  eGrid * grid, std::ostream & s );

    eCamera(eGrid *grid, rViewport *vp,ePlayerNetID *owner,ePlayer *lp,eCamMode m=CAMERA_IN, bool rMain=true);
    virtual ~eCamera();

    eGameObject * Center() const;
    void SetCenter(eGameObject * c);

    eCoord CenterPos() const;
    eCoord CenterDir() const;
    virtual eCoord CenterCycleDir() const;

    virtual REAL SpeedMultiplier() const { return 1; }

    eCoord CenterCamDir() const;
    eCoord CenterCamTop() const;
    eCoord CenterCamPos() const;
    REAL  CenterCamZ() const;

    REAL  CenterZ() const;
    REAL  CenterSpeed() const;

    const eCoord& CameraDir() const {return dir;}
    const eCoord& CameraPos() const {return pos;}
    eCoord        CameraGlancePos() const {return pos;}  //! CHECK: this method is redundant with CameraPos(). I leave removing it to you since it is called externally.
    REAL          CameraZ  () const {return z;}
    REAL          CameraRise  () const {return rise;}

    void SetCameraDir(eCoord const& pDir) {dir = pDir;}
    void SetCameraPos(eCoord const& pPos) {pos = pPos;}
    void SetCameraZ  (REAL pZ) {z = pZ;}
    void SetCameraRise  (REAL pRise) {rise = pRise;}

    bool CenterAlive() const;

    bool CenterCockpitFixedBefore() const;
    void CenterCockpitFixedAfter() const;

    void SwitchView();
    void SwitchCenter(int d);
    bool Act(uActionCamera *act,REAL x);

    eCamMode GetCamMode() {return mode;}
    bool SetCamMode(eCamMode m);		//! Set camera mode, return true if change is allowed and complete, otherwise false

#ifndef DEDICATED
    void Render();
    void SoundMix(Sint16 *dest,unsigned int len);
    void GetSoundVolume(eGameObject const &go, REAL &r, REAL &l, REAL &dopplerPitch) const; // calculates right and left volume factors of a game object
private:
    void SoundMixGameObject(Sint16 *dest,unsigned int len,eGameObject *go);
public:
#endif

    virtual void Timestep(REAL ts);

    REAL Dist(){return distance;}

    /*
    static int    Number(){return se_cameras.Len();}
    static const eCoord& PosNum(int i){
      if (i<se_cameras.Len())
        return se_cameras(i)->lastPos;
      else
        return se_zeroCoord;
    }
    static const eCoord& DirNum(int i){
      if (i<se_cameras.Len())
        return se_cameras(i)->dir;
      else
        return se_zeroCoord;
    }

    static REAL HeightNum(int i){
      if (i<se_cameras.Len())
        return se_cameras(i)->z;
      else
        return 0;
    }
    */

    static void s_Timestep(eGrid *grid, REAL time);

    int DirectionWinding() const;
    int WindingNumber() const;
private:
    //! make sure CenterPos() + dirFromTarget() is visible from pos
    bool Bound( REAL ratio, eCoord & pos, eCoord const & dirFromTarget, REAL & hitCache );

    enum HitCacheSize{ hitCacheSize = 3 };
    REAL hitCache_[hitCacheSize];

    REAL _totalContinuousSoundVolume{};
    REAL _totalContinuousSoundNormalizer{0};
    REAL _totalContinuousSoundNormalizerSmoother{1};
};

/*
inline int    NumberOfCameras(){return eCamera::Number();}
inline const eCoord& CameraPos(int i){return eCamera::PosNum(i);}
inline const eCoord& CameraDir(int i){return eCamera::DirNum(i);}
inline REAL CameraHeight(int i){return eCamera::HeightNum(i);}
*/


#endif
