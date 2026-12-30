#include "client/application/ClientApplication.hpp"
#include "client/screen/screens/ScreenSupport.hpp"
#include "client/services/update/Updater.hpp"
#include "client/systems/renderer/FrameLoop.hpp"
#include "client/ui/GuiViewport.hpp"
#include "util/Clock.hpp"
#include "util/Log.hpp"

#include <utility>

namespace perlin {

    void ClientApplication::leaveToServerList(ui::Hud& hud) {
        Log("perlin", "left {}, back to the server list", options.server);
        const bool cancelledJoin = !inSingleplayer && loading.IsOpen();
        screen::LeaveWorldScreens(screenHost, hud, OwnedSession());
        replayStudio.FinishRecording("you left the server");
        replayCtl.DetachSession();
        connectGeneration++;
        Accounts().CancelConnect();
        setStatusHint({});
        sessionReady = false;
        if (session) {
            session->Connection().Cancel();
            // A loading-screen cancel must not join transport or authentication
            // threads while the menu is waiting for its first frame.
            if (cancelledJoin)
                retireCancelledJoin = true;
            else if (connectsInFlight.load() == 0 && !session->Connection().transferring) {
                session->Disconnect();
                session->Connection().friendLease = nullptr;
            }
            retiredSessions.push_back(std::move(session));
        }
        serverBrowser.ReleaseFriendLease();
        particleLevel = nullptr;
        hud.Overlay().ClearOverlay();
        hud.Overlay().ClearExitOverlay();
        form.closing = false;
        screens.Close(disconnect);
        disconnect.textMode = disconnect.leftDown = false;
        disconnect.signature.clear();
        screens.Close(loading);
        loading.textMode = loading.leftDown = false;
        loading.signature.clear();
        loading.startAt = {};
        loading.transition.End();
        packManager.RequestLevelUnload();
        titleScreen.active = true;
        titleScreen.returnToServers = !inSingleplayer;
        titleScreen.returnToWorlds = inSingleplayer;
        worldIcon.Cancel();
        pendingWorldScreenshot = false;
#ifdef PERLIN_SINGLEPLAYER
        if (inSingleplayer)
            singleplayerServer.Stop();
#endif
        inSingleplayer = false;
    }

    bool ClientApplication::worldCovered() const {

        return titleScreen.active || titleScreen.IsOpen() || loading.IsOpen() || disconnect.IsOpen() ||
               (session && !loading.done && !loading.modHidden && !holdsPicture());
    }

    bool ClientApplication::holdsPicture() const {
        const GameSession* live = OwnedSession();
        return live && live->Connection().InGame() && !disconnect.IsOpen() && !replayStudio.Exporting() &&
               loading.transition.HoldsPicture(Clock::now());
    }
}
