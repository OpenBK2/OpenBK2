#include "stdafx.h"

#include "3Dmotor/GfxBuffers.h"
#include "3Dmotor/RectLayout.h"
#include "CursorInternal.h"
#include "Misc/Tools.h"
#include "ReplayCursorTiming.h"
#include "System/Dg.h"
#include "System/Streams.h"
#include "System/VFSOperations.h"
#include "System/WinCursor.h"
#include "System/WinFrame.h"
#include "System/WinImageFormats.h"
#include "UI/UIVisitor.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

#include <fmt/format.h>

BASIC_REGISTER_CLASS( SCENEB2, ICursor );

namespace
{
// Blend the overlay once per decoded frame. Keep the original alpha mask, including soft edges.
void TintReplayFrame( NWinImage::SImage &image, uint32_t nColor )
{
	const NGfx::SPixel8888 tint( nColor );
	if ( tint.a == 0 )
	{
		return;
	}
	const auto blend = [tint]( uint32_t channel, uint32_t overlay )
	{ return ( channel * ( 255 - tint.a ) + overlay * tint.a + 127 ) / 255; };
	for ( uint32_t &pixel : image.pixels )
	{
		NGfx::SPixel8888 source( pixel );
		source.r = blend( source.r, tint.r );
		source.g = blend( source.g, tint.g );
		source.b = blend( source.b, tint.b );
		pixel = source.dwColor;
	}
}

// Keep the decoded pixels so the renderer can recreate a lost texture.
class CReplayCursorFrame : public CPtrFuncBase<NGfx::CTexture>
{
	OBJECT_NOCOPY_METHODS( CReplayCursorFrame );

	void Recalc() override
	{
		pValue = NGfx::MakeTexture( GetNextPow2( image.nWidth ),
		                            GetNextPow2( image.nHeight ),
		                            1,
		                            NGfx::SPixel8888::ID,
		                            NGfx::REGULAR,
		                            NGfx::CLAMP );
		if ( !IsValid( pValue ) )
		{
			return;
		}
		NGfx::CTextureLock<NGfx::SPixel8888> lock( pValue, 0, NGfx::INPLACE );
		for ( int y = 0; y < lock.GetSizeY(); ++y )
		{
			if ( y < image.nHeight )
			{
				std::memcpy( lock[y], image.pixels.data() + y * image.nWidth, image.nWidth * sizeof( uint32_t ) );
			}
			const int nStart = y < image.nHeight ? image.nWidth : 0;
			std::fill( lock[y] + nStart, lock[y] + lock.GetSizeX(), NGfx::SPixel8888( 0 ) );
		}
	}

public:
	NWinImage::SImage image;
};

struct SReplayAnimation
{
	std::vector<CObj<CReplayCursorFrame>> frames;
	std::vector<int> sequence;
	NReplayCursor::CAnimationTiming timing;

	void Load( const std::string &szFile, uint32_t nColor )
	{
		CFileStream file( NVFS::GetMainVFS(), szFile );
		if ( !file.IsOk() || file.GetSize() <= 0 )
		{
			return;
		}
		std::vector<uint8_t> bytes( file.GetSize() );
		file.Read( bytes.data(), file.GetSize() );
		NWinImage::SAniInfo ani;
		if ( !NWinImage::ReadAni( &ani, bytes.data(), bytes.size() ) )
		{
			// A static .cur has a single image directory at offset zero.
			ani.frameOffsets = { 0 };
			ani.sequence = { 0 };
			ani.delays = { 1 };
		}
		frames.resize( ani.frameOffsets.size() );
		for ( size_t i = 0; i < ani.sequence.size(); ++i )
		{
			const int nFrame = ani.sequence[i];
			if ( !frames[nFrame] )
			{
				const size_t nOffset = ani.frameOffsets[nFrame];
				std::vector<NWinImage::SImageInfo> images;
				if ( !NWinImage::GetImages( &images, bytes.data(), bytes.size(), nOffset ) )
				{
					return;
				}
				const int nIndex = NWinImage::SelectImage( images, 32 );
				frames[nFrame] = new CReplayCursorFrame;
				if ( nIndex < 0 ||
				     !NWinImage::DecodeImage( &frames[nFrame]->image, bytes.data(), bytes.size(), nOffset, nIndex ) )
				{
					return;
				}
				TintReplayFrame( frames[nFrame]->image, nColor );
			}
			timing.AddStep( ani.delays[i] );
		}
		sequence = std::move( ani.sequence );
	}
};
} // namespace

struct CCursor::SReplayCursor
{
	using Clock = std::chrono::steady_clock;
	std::unordered_map<std::string, SReplayAnimation> animations;
	const SReplayAnimation *pAnimation = nullptr;
	Clock::time_point started;
	NReplayCursor::CViewerIdle idle;
	CVec2 vPos = VNULL2;

	const SReplayAnimation *Find( const std::string &szFile, uint32_t nColor )
	{
		auto [it, bNew] = animations.try_emplace( szFile );
		if ( bNew )
		{
			it->second.Load( szFile, nColor );
		}
		return it->second.sequence.empty() ? nullptr : &it->second;
	}
};

void CCursor::SetReplayCursorColor( uint32_t nColor )
{
	// Reloading a mod can replace both the tint and the images at the same paths.
	HideReplayCursor();
	pReplayCursor.reset();
	nReplayCursorColor = nColor;
}

void CCursor::SetReplayCursor( int nMode, const CVec2 &vPos )
{
	if ( !pReplayCursor )
	{
		pReplayCursor = std::make_unique<SReplayCursor>();
	}
	auto &replay = *pReplayCursor;
	const auto mode = modesFiles.find( nMode );
	const auto *pAnimation = mode == modesFiles.end() ? nullptr : replay.Find( mode->second, nReplayCursorColor );
	if ( !pAnimation )
	{
		const auto fallback = modesFiles.find( 0 );
		if ( fallback != modesFiles.end() )
		{
			pAnimation = replay.Find( fallback->second, nReplayCursorColor );
		}
	}
	if ( !pAnimation )
	{
		HideReplayCursor();
		return;
	}

	const auto now = SReplayCursor::Clock::now();
	const CVec2 vViewer = GetPos();
	if ( replay.pAnimation != pAnimation )
	{
		replay.pAnimation = pAnimation;
		replay.started = now;
	}
	replay.vPos = vPos;
	// Idle time belongs to the viewer, independent of replay speed and pause.
	SetViewerIdle( replay.idle.Update( now, vViewer.x, vViewer.y ) );
}

void CCursor::SetViewerIdle( bool bIdle )
{
	if ( bViewerIdle == bIdle )
	{
		return;
	}
	bViewerIdle = bIdle;
	OnSetCursor();
#if !BOOST_OS_WINDOWS
	// SDL keeps the previous cursor visible when SetCursor receives a null frame.
	NWinFrame::ShowCursor( !bViewerIdle );
#endif
}

void CCursor::HideReplayCursor()
{
	if ( pReplayCursor )
	{
		pReplayCursor->pAnimation = nullptr;
		pReplayCursor->idle = {};
	}
	SetViewerIdle( false );
}

void CCursor::VisitReplayCursor( IUIVisitor *pVisitor )
{
	if ( !pReplayCursor || !pReplayCursor->pAnimation )
	{
		return;
	}
	const auto &replay = *pReplayCursor;
	const auto &animation = *replay.pAnimation;
	const auto elapsed = SReplayCursor::Clock::now() - replay.started;
	const int nFrame = animation.sequence[animation.timing.StepAt( elapsed )];
	CReplayCursorFrame *pFrame = animation.frames[nFrame];
	const auto &image = pFrame->image;
	CRectLayout rects;
	rects.AddRect( std::round( replay.vPos.x ) - image.nHotX,
	               std::round( replay.vPos.y ) - image.nHotY,
	               image.nWidth,
	               image.nHeight,
	               CTRect<float>( 0, 0, image.nWidth, image.nHeight ) );
	pVisitor->VisitUITextureRect( pFrame, 3, rects );
}

CCursor::CCursor()
	: nCurrMode( 0 )
	, hCurrCursor( 0 )
	, nCurrStep( 0 )
	, nStepCount( 0 )
	, bAcquired( false )
	, bShow( true )
	, bCanShow( true )
{
	Show( false );
}

CCursor::~CCursor()
{
	ClearModes();
}

void CCursor::ClearModes()
{
	HideReplayCursor();
	pReplayCursor.reset();
	for ( CModesMap::iterator it = modes.begin(); it != modes.end(); ++it )
	{
		if ( it->second != 0 )
		{
			NWinCursor::DestroyCursor( it->second );
		}
	}
	modes.clear();
	// hCurrCursor points into what was just freed, so it goes with them
	hCurrCursor = 0;
	nCurrStep = 0;
	nStepCount = 0;
}

void CCursor::RegisterMode( const int nMode, const std::string &szFileName )
{
	//	NI_ASSERT( modes.find(nMode) == modes.end(), StrFmt("Cursor mode %d already registered", nMode) );
	if ( szFileName.empty() || szFileName == " " )
	{
		return;
	}

	//
	NWinCursor::TCursor hCursor = NWinCursor::LoadCursor( szFileName );
	NI_ASSERT( hCursor != 0, fmt::format( "Can't load cursor \"{}\" from file", szFileName ) );
	if ( hCursor != 0 )
	{
		modes[nMode] = hCursor;
		modesFiles[nMode] = szFileName;
	}
}

bool CCursor::SetMode( const int nMode )
{
	if ( !modes.empty() )
	{
		nCurrMode = nMode;
		CModesMap::const_iterator posCursor = modes.find( nMode );
		if ( posCursor == modes.end() )
		{
			posCursor = modes.find( 0 );
		}
		//	hCurrCursor = modes[eMode];
		// Only a change of cursor restarts the animation, which is what Win32
		// does when a new animated cursor is set. Testing the cursor rather than
		// the mode matters because the callers set a mode every frame, and
		// restarting on each of those would leave the animation on frame one
		// forever.
		if ( hCurrCursor != posCursor->second )
		{
			hCurrCursor = posCursor->second;
			RestartAnimation();
		}
		OnSetCursor();

		return true;
	}
	else
	{
		return false;
	}
}

void CCursor::RestartAnimation()
{
	nCurrStep = 0;
	nStepCount = NWinCursor::GetStepCount( hCurrCursor );
	timeNextStep = std::chrono::steady_clock::now() +
	               std::chrono::milliseconds( NWinCursor::GetStepDelay( hCurrCursor, nCurrStep ) );
}

void CCursor::Step()
{
	// One step means a still cursor, and it is what every cursor reports on
	// Windows, so this is where that platform leaves.
	if ( nStepCount <= 1 || !bShow || !bCanShow )
	{
		return;
	}

	const std::chrono::steady_clock::time_point timeNow = std::chrono::steady_clock::now();
	if ( timeNow < timeNextStep )
	{
		return;
	}
	// Driven by absolute time rather than by counting frames, so the animation
	// runs at the rate the file asks for whatever the frame rate is, and a hitch
	// skips the steps it slept through instead of leaving the animation
	// permanently behind the clock. The loop terminates because a step that
	// exists is at least one jiffy long.
	while ( timeNow >= timeNextStep )
	{
		nCurrStep = ( nCurrStep + 1 ) % nStepCount;
		timeNextStep += std::chrono::milliseconds( NWinCursor::GetStepDelay( hCurrCursor, nCurrStep ) );
	}
	OnSetCursor();
}

void CCursor::OnSetCursor()
{
	if ( bCanShow )
	{
		NWinFrame::SetCursor( bShow && !bViewerIdle ? NWinCursor::GetStepFrame( hCurrCursor, nCurrStep ) : 0 );
	}
}

void CCursor::Show( const bool _bShow )
{
	bShow = _bShow;
	if ( bShow )
	{
		SetMode( nCurrMode );
	}
	else
	{
		NWinFrame::SetCursor( 0 );
	}
}

void CCursor::CanShow( const bool _bCanShow )
{
	bCanShow = _bCanShow;
	if ( !bCanShow )
	{
		Show( false );
	}
	//	else
	//		OnSetCursor();
}

void CCursor::SetBounds( const int x1, const int y1, const int x2, const int y2 )
{
	rcClip.Set( x1, y1, x2, y2 );
	AcquireLocal();
}

void CCursor::AcquireLocal()
{
	// WinFrame transforms logical bounds and reapplies them after activation.
	NWinFrame::SetMouseBounds( rcClip.left, rcClip.top, rcClip.right, rcClip.bottom, bAcquired );
}

void CCursor::Acquire( const bool bAcquire )
{
	bAcquired = bAcquire;
	AcquireLocal();
}

void CCursor::SetPos( const int nX, const int nY )
{
	NWinFrame::SetMousePos( float( nX ), float( nY ) );
}

const CVec2 CCursor::GetPos() const
{
	float x = 0, y = 0;
	NWinFrame::GetMousePos( &x, &y );
	return CVec2( x, y );
}

int CCursor::operator&( IBinSaver &saver )
{
	saver.Add( 1, &nCurrMode );
	saver.Add( 2, &rcClip );
	saver.Add( 3, &bAcquired );
	saver.Add( 4, &bShow );
	saver.Add( 5, &modesFiles );
	saver.Add( 6, &bCanShow );
	//
	if ( saver.IsReading() )
	{
		// ClearModes rather than a bare clear(): the cursors registered before
		// the load are about to be registered again, and off Windows each one is
		// now a whole animation's worth of SDL cursors to leak.
		ClearModes();
		std::unordered_map<int, std::string> modesFilesCopy = modesFiles;
		modesFiles.clear();
		for ( std::unordered_map<int, std::string>::iterator iter = modesFilesCopy.begin(); iter != modesFilesCopy.end();
		      ++iter )
		{
			RegisterMode( iter->first, iter->second );
		}

		Show( bShow );
	}
	//
	return 0;
}

ICursor *CreateCursor()
{
	return new CCursor();
}

REGISTER_SAVELOAD_CLASS( SCENEB2, 0x1007AC00, CCursor )
