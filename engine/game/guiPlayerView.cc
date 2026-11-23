//-----------------------------------------------------------------------------
// Torque Game Engine
// Copyright (C) GarageGames.com, Inc.
//-----------------------------------------------------------------------------

#include "gui/core/guiCanvas.h"
#include "game/guiPlayerView.h"
#include "console/consoleTypes.h"

// FIXME: This constant can sometimes be smaller than mMinOrbitDist...
static const F32 MaxOrbitDist = 40.0f;
static const S32 MaxAnimations = 6;

IMPLEMENT_CONOBJECT( GuiPlayerView );

//------------------------------------------------------------------------------
GuiPlayerView::GuiPlayerView() : GuiTSCtrl()
{
   mCameraLocked = false;
   mbUnlit = false;
   mActive = true;
   mMouseState = None;
   mModel = NULL;
   mLastMousePoint.set( 0, 0 );
   lastRenderTime = 0;
   mAnimThread = 0;

   mLightDirection.set(0.f, 0.f, 1.f);
   mCameraDeltaRot.set(0.f, 0.f, 0.f);
   mCameraMatrix.identity();
   mCameraRot.set(0, 0, 3.9);
   mCameraPos.set(0, 1.75, 1.25);
   mCameraMatrix.setColumn(3, mCameraPos);
   setCamera();
}


//------------------------------------------------------------------------------
GuiPlayerView::~GuiPlayerView()
{
   clearImages();
   if ( mModel )
   {
      delete mModel;
      mModel = NULL;
   }
}

void GuiPlayerView::initPersistFields()
{
    Parent::initPersistFields();

    addGroup("Display");
    addField("unlit", TypeBool, Offset(mbUnlit, GuiPlayerView));
    addField("cameraEulerRot", TypePoint3F, Offset(mCameraRot, GuiPlayerView));
    addField("cameraDeltaRot", TypePoint3F, Offset(mCameraDeltaRot, GuiPlayerView));
    addField("lockCamera", TypeBool, Offset(mCameraLocked, GuiPlayerView));
    addField("lightDirection", TypePoint3F, Offset(mLightDirection, GuiPlayerView));
    endGroup("Display");
}

//------------------------------------------------------------------------------
ConsoleMethod( GuiPlayerView, setModel, void, 4, 4, "playerView.setModel( playermodel, skin )" )
{
   argc;
   object->setPlayerModel( argv[2].toString(), argv[3].toString() );
}

ConsoleMethod(GuiPlayerView, setImage, void, 4, 5, "playerView.setImage( playermodel, skin, mountN = 0 )")
{
    object->setImage( argv[2].toString(), argv[3].toString(), argc == 4 ? 0 : argv[4].getInt());
}

ConsoleMethod( GuiPlayerView, setSeq, void, 3, 3, "playerView.setSeq( name )" )
{
   argc;
   object->setPlayerSeq( argv[2].toString() );
}

ConsoleMethod(GuiPlayerView, setModelColor, void, 3, 4, "playerView.setModelColor( [nodeName,] colorF )")
{
    ColorF color(1.f, 1.f, 1.f, 1.f);
    color = argv[argc-1].getColorF();

    // nodeName can be a null string to recolor the first mesh object.
    if (argc > 3)   object->setModelColor(argv[2].toString(), color);
    else            object->setModelColor(NULL, color);
}

ConsoleMethod(GuiPlayerView, setImageColor, void, 4, 5, "playerView.setImageColor( mountPoint, [nodeName,] colorF )")
{
    ColorF color(1.f, 1.f, 1.f, 1.f);
    color = argv[argc-1].getColorF();

    // nodeName can be a null string to recolor the first mesh object.
    if (argc > 4)   object->setImageColor(argv[2].getInt(), argv[3].toString(), color);
    else            object->setImageColor(argv[2].getInt(), NULL, color);
}

ConsoleMethod(GuiPlayerView, fitModel, void, 2, 2, "playerView.fitModel() - Calculate ideal FOV for model")
{
    object->fitModel();
}

//------------------------------------------------------------------------------
bool GuiPlayerView::onWake()
{
   if ( !Parent::onWake() )
      return( false );

   return( true );
}

//------------------------------------------------------------------------------
void GuiPlayerView::onMouseDown( const GuiEvent &event )
{
   if ( mCameraLocked || !mActive || !mVisible || !mAwake )
      return;

   mMouseState = Rotating;
   mLastMousePoint = event.mousePoint;
   mouseLock();
   Con::executef(this, 1, "onMouseDown");
}


//------------------------------------------------------------------------------
void GuiPlayerView::onMouseUp( const GuiEvent &/*event*/ )
{
   mouseUnlock();
   mMouseState = None;
   Con::executef(this, 1, "onMouseUp");
}


//------------------------------------------------------------------------------
void GuiPlayerView::onMouseDragged( const GuiEvent &event )
{
   if ( mCameraLocked || mMouseState != Rotating )
      return;

   Point2I delta = event.mousePoint - mLastMousePoint;
   mLastMousePoint = event.mousePoint;

   mCameraRot.x += ( delta.y * 0.01 );
   mCameraRot.z += ( delta.x * 0.01 );
}


//------------------------------------------------------------------------------
void GuiPlayerView::onRightMouseDown( const GuiEvent &event )
{
   if ( mCameraLocked )
       return;

   mMouseState = Zooming;
   mLastMousePoint = event.mousePoint;
   mouseLock();
}


//------------------------------------------------------------------------------
void GuiPlayerView::onRightMouseUp( const GuiEvent &/*event*/ )
{
   mouseUnlock();
   mMouseState = None;
}


//------------------------------------------------------------------------------
void GuiPlayerView::onRightMouseDragged( const GuiEvent &event )
{
   if ( mCameraLocked || mMouseState != Zooming )
      return;

   S32 delta = event.mousePoint.y - mLastMousePoint.y;
   mLastMousePoint = event.mousePoint;

   mOrbitDist += ( delta * 0.01 );
}

// TODO: Load a TSShapeConstructor if necessary...
void GuiPlayerView::setPlayerSeq( char const* seq )
{
    if (!mModel || !mAnimThread)
        return;

    S32 iSeq = mModel->getShape()->findSequence(seq);
    if (iSeq != -1)
    {
        mModel->setPos(mAnimThread, 0);
        mModel->setTimeScale(mAnimThread, 1);
        mModel->setSequence(mAnimThread, iSeq, 0);
    }
}

//------------------------------------------------------------------------------
void GuiPlayerView::clearImages()
{
    for (PreviewImage& img : mImages)
        if (img.shape)
        {
            delete img.shape;
            img.shape = NULL;
        }
    mImages.clear();
}

void GuiPlayerView::setCamera()
{
    if (mModel)
    {
        mOrbitPos = mModel->getShape()->center;
        mMinOrbitDist = mModel->getShape()->radius;
    }
    else
    {
        mOrbitPos.set(0, 0, 0);
        mOrbitDist = 3.5f;
    }
}

void GuiPlayerView::fitModel()
{
    if (!mModel)
        return;

    Box3F bounds;
    mModel->computeBounds(0, bounds);
    F32 radius = bounds.getVolume() * .5f;

    // get the camera out of the model, and avoid obtuse angle
    if ((radius * radius) > mOrbitDist)
        mOrbitDist = radius * 2.f;

    F32 b = mAsin(radius / mAbs(mOrbitDist));
    mForceFOV = (b / M_PI_F) * 360.f;
}

void GuiPlayerView::setModelColor(const char* object, const ColorF& color)
{
    if (!mModel)
        return;

    mModel->reColor(object, color);
}

void GuiPlayerView::setImageColor(S32 mountPoint, const char* object, const ColorF& color)
{
    if (!mModel)
        return;

    for (U32 i = 0; i < mImages.size(); ++i)
    {
        PreviewImage& img = mImages[i];
        if (img.shape && img.shapeNode == mountPoint)
            img.shape->reColor(object, color);
    }
}

void GuiPlayerView::setPlayerModel(const char* shape, const char* skin)
{
   // Stuff random rotation values in...
   // No? Maybe don't, please?
   // mCameraRot.z = gRandGen.randF(-4.14, -1);

   if ( mModel )
   {
      delete mModel;
      mModel = NULL;
   }

   // Clear images (their shapes and consequently their mounting data)
   clearImages();

   mAnimThread = 0;

   Resource<TSShape> hShape = ResourceManager->load(shape);
   if ( !bool( hShape ) )
      return;

   mModel = new TSShapeInstance( hShape, true );
   AssertFatal( mModel, "ERROR!  Failed to load model!" );

   // Set the skin:
   if ( !mModel->ownMaterialList() )
      mModel->cloneMaterialList();

   StringHandle shSkin = StringHandle(skin);
   mModel->reSkin(shSkin);

   // Initialize camera values:
   setCamera();

   // initialize anim thread
   mAnimThread = mModel->addThread();

   // the first time recording
   lastRenderTime = Platform::getVirtualMilliseconds();
}

void GuiPlayerView::setImage( char const* image, const char* skin, S32 shapeNode )
{
    if (!mModel || !mModel->getShape()) // Not sure if this is possible, whatever!
        return;

    char shapeMount[128]{};

    // create an image here, populating a new PreviewImage all at once if it is found.
    Resource<TSShape> imShape;
    if (image && image[0])
        imShape = ResourceManager->load(image);
    // they're trying to take an image away from the model...
    else
    {
        dSprintf(shapeMount, 127, "mount%d", shapeNode);
        S32 actualShapeNode = mModel->getShape()->findNode(shapeMount);
        if (actualShapeNode != -1)
        {
            for (U32 i = 0; i < mImages.size(); ++i)
            {
                PreviewImage& img = mImages[i];
                if (img.shapeNode == actualShapeNode)
                {
                    if (img.shape)
                        delete img.shape;
                    mImages.erase_fast(i);
                    break;
                }
            }
        }
    }

    if (!bool(imShape))
        return;

    mImages.increment();
    PreviewImage& img = mImages.last();

    dSprintf(shapeMount, 127, "mount%d", shapeNode);
    img.shapeNode = mModel->getShape()->findNode(shapeMount);
    img.imageNode = getMax(0, imShape->findNode("mountPoint"));

    if (img.shapeNode == -1)
    {
        mImages.decrement();
        return;
    }

    img.shape = new TSShapeInstance(imShape, true);
    // Set the skin:
    if ( !img.shape->ownMaterialList() )
       img.shape->cloneMaterialList();

    StringHandle shSkin = StringHandle(skin);
    img.shape->reSkin(shSkin);

    AssertFatal(img.shape, "ERROR!  Failed to load Weapon Model!");
}

void GuiPlayerView::getImageTransform( PreviewImage const& image, MatrixF *mat )
{
   MatrixF weapTrans = image.shape->mNodeTransforms[image.imageNode];
   Point3F weapOffset = -weapTrans.getPosition();
   MatrixF modelTrans = mModel->mNodeTransforms[image.shapeNode];
   modelTrans.mulP( weapOffset );
   modelTrans.setPosition( weapOffset );
   *mat = modelTrans;
}

//------------------------------------------------------------------------------
bool GuiPlayerView::processCameraQuery( CameraQuery* query )
{
   // Make sure the orbit distance is within the acceptable range:
   mOrbitDist = ( mOrbitDist < mMinOrbitDist ) ? mMinOrbitDist : ( ( mOrbitDist > MaxOrbitDist ) ? MaxOrbitDist : mOrbitDist );

   // Adjust the camera so that we are still facing the model:
   Point3F vec;
   MatrixF xRot, zRot;
   xRot.set( EulerF( mCameraRot.x, 0, 0 ) );
   zRot.set( EulerF( 0, 0, mCameraRot.z ) );

   mCameraMatrix.mul( zRot, xRot );
   mCameraMatrix.getColumn( 1, &vec );
   vec *= mOrbitDist;
   mCameraPos = mOrbitPos - vec;

   query->nearPlane = 0.1;
   query->farPlane = 2100.0;
   query->fov = 3.1415 / 3.5;
   mCameraMatrix.setColumn( 3, mCameraPos );
   query->cameraMatrix = mCameraMatrix;

   return( true );
}


//------------------------------------------------------------------------------
void GuiPlayerView::renderWorld( const RectI &updateRect )
{
   if ( !(bool)mModel /* || !(bool)mWeapon */)
      return;

   S32 time = Platform::getVirtualMilliseconds();
   S32 dt = time - lastRenderTime;
   lastRenderTime = time;

   glClear( GL_DEPTH_BUFFER_BIT );
   glMatrixMode( GL_MODELVIEW );

   glEnable( GL_DEPTH_TEST );
   glDepthFunc( GL_LEQUAL );

   if (!mbUnlit)
   {
       glEnable(GL_LIGHTING);
       glEnable(GL_LIGHT0);
       
       F32 diff[]{ 1.f, 1.f, 1.f, 1.f };
       F32 amb[]{ .6f, .6f, .6f, 1.f };
       glLightfv(GL_LIGHT0, GL_DIFFUSE, diff);
       glLightfv(GL_LIGHT0, GL_AMBIENT, amb);

       mLightDirection.normalizeSafe();
       Point4F lightVec(mLightDirection.x, mLightDirection.y, mLightDirection.z, 0.f);
       glLightfv(GL_LIGHT0, GL_POSITION, static_cast<F32*>(lightVec));
   }

   // Calculate corrected MS dt
   F32 fdt = dt * 0.001f;

   // Spin if there is a delta rotation specified
   mCameraRot += mCameraDeltaRot * fdt;

   // animate and render
   if (mAnimThread)
      mModel->advanceTime(fdt, mAnimThread);
   mModel->animate();
   mModel->render();

   // render images, if we have any
   for (PreviewImage const& image : mImages)
   {
      MatrixF mat;
      getImageTransform( image, &mat );
      glPushMatrix();
      dglMultMatrix( &mat );

      image.shape->animate();
      image.shape->render();

      glPopMatrix();
   }

   if (!mbUnlit)
   {
       glDisable(GL_LIGHT0);
       glDisable(GL_LIGHTING);
   }

   glDisable( GL_DEPTH_TEST );
   dglSetClipRect( updateRect );
   dglSetCanonicalState();
}

void GuiPlayerView::onMouseEnter(const GuiEvent & event)
{
   Con::executef(this, 1, "onMouseEnter");
}

void GuiPlayerView::onMouseLeave(const GuiEvent & event)
{
   Con::executef(this, 1, "onMouseLeave");
}
