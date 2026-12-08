// GPL-3.0-or-later with the CommonLibSF linking/modding exceptions.
// Native companion source. Python authoring tools retain their separate license.
#include <SFSE/SFSE.h>
#include <RE/Starfield.h>
#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <cstdint>
#include <limits>
#include <cmath>
#include <map>
#include <format>
#include <charconv>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <ShlObj.h>
#include <filesystem>
#include <vector>
#include <algorithm>
#include <Xinput.h>
#ifdef max
#undef max
#endif
#ifdef min
#undef min
#endif
#include "OSFSettings.h"
#include "NavigationState.h"
#include "StatMemory.h"
#include "ArtworkCache.h"
#include "ArtworkTheme.h"
#include "ArtworkRandom.h"
#include "SavePlaytime.h"
#include "LoadingAudio.h"



namespace
{
    bool g_useGameplaySettings=false;
    bool g_useInstallerSettings=false;
    void RefreshStandalone() noexcept;
    #include "LSCSettings.inl"
    #include "GameplaySettings.inl"
    constexpr REL::Version kRuntime{1, 16, 244, 0};
    constexpr std::uint32_t kCreditForm = 0x0000000F;
    using Clock = std::chrono::steady_clock;
    // Never destroyed: releasing XAudio2 from a global destructor runs during
    // process exit, where it can hang the game on quit. Windows reclaims it.
    TransitReport::LoadingAudio& g_loadingAudio = *new TransitReport::LoadingAudio;
    bool g_loadingAudioAvailable=false;

    // Scoped to one full LoadingMenu. A queued replacement hide bypasses the hold.
    enum class Confirmation { idle, waitingForRelease, readyForPress, waitingForKeyUp, closing };
    struct LoadingConfirmation
    {
        RE::IMenu* menu{nullptr};
        bool fullPanel{false};
        Confirmation state{Confirmation::idle};
        Clock::time_point lastMoviePoll{};
        Clock::time_point musicEligibleSince{};
        bool musicStarted{false};
        bool promptReported{false};
        int faction{-1};
        std::uint64_t session{};
    };
    std::mutex g_confirmationMutex;
    LoadingConfirmation g_confirmation;
    std::uint64_t g_loadingSession{};

    bool WaitForLoadingInput()
    {
        std::scoped_lock lock(g_settingsMutex);
        return g_displaySettings.at("confirm_after_loading") != 0;
    }

    using LoadingMessageHandler = RE::UI_MESSAGE_RESULT (*)(RE::IMenu*, RE::UIMessageData&);
    REL::Relocation<LoadingMessageHandler> g_originalLoadingMessage;

    RE::UI_MESSAGE_RESULT ProcessLoadingMessage(RE::IMenu* menu, RE::UIMessageData& message)
    {
        if (message.type == RE::UI_MESSAGE_TYPE::kShow)
        {
            std::scoped_lock lock(g_confirmationMutex);
            g_confirmation = {menu};
            g_confirmation.session = ++g_loadingSession;
        }
        else if (message.type == RE::UI_MESSAGE_TYPE::kHide)
        {
            const bool enabled = WaitForLoadingInput();
            std::scoped_lock lock(g_confirmationMutex);
            auto& confirmation = g_confirmation;
            if (enabled && confirmation.menu == menu && confirmation.fullPanel &&
                confirmation.state != Confirmation::closing && RE::UIMessageQueue::GetSingleton())
            {
                if (confirmation.state == Confirmation::idle)
                {
                    confirmation.state = Confirmation::waitingForRelease;
                    confirmation.lastMoviePoll = Clock::now();
                    REX::INFO("TR exit confirmation: holding the completed loading screen for E/A.");
                }
                // In this runtime the hide dispatcher skips menu removal on kIgnore.
                return RE::UI_MESSAGE_RESULT::kIgnore;
            }
        }
        return g_originalLoadingMessage(menu, message);
    }

    class LoadingMenuCloseSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
    {
        RE::BSEventNotifyControl ProcessEvent(
            const RE::MenuOpenCloseEvent& event,
            RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
        {
            if (!event.opening && event.menuName == "LoadingMenu")
            {
                {
                    std::scoped_lock lock(g_confirmationMutex);
                    g_confirmation = {};
                    g_loadingAudio.SetPlaying(false);
                }
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };
    LoadingMenuCloseSink g_loadingMenuCloseSink;

    struct Snapshot
    {
        // Extra-stat snapshot
        std::map<std::string,std::string> extra;
        std::string milestones;
        bool ready{false};
        bool creditsAvailable{false};
        std::uint64_t credits{0};
        std::uint64_t sequence{0};
        std::uint64_t generation{0};
        std::string character;
        std::string location;
        std::string status{"waiting for loaded gameplay"};
        Clock::time_point captured{};
    };
    std::mutex g_mutex;
    Snapshot g_snapshot;
    struct UIStats
    {
        std::string character;
        double level{0}, xp{0}, nextXP{0};
        std::uint64_t generation{0};
        bool valid{false};
    };
    UIStats g_uiStats;
    bool g_fullPanelActive{false};


    Clock::time_point g_lastAttempt{};
    bool g_started{false};

    std::mutex g_captureMutex;
    Clock::time_point g_counterReadySince{};
    Clock::time_point g_nextCounterScan{};
    std::map<std::string,std::string> g_counterValues;
    std::map<std::string,std::string> g_sessionBaseline;
    std::string g_sessionMilestones;
    std::string g_counterCharacter;
    struct CounterScan
    {
        bool active{false};
        std::uintptr_t table{0};
        std::uint32_t count{0}, cursor{0}, slices{0};
        std::map<std::string,std::string> pending;
        Clock::time_point started{};
        double workMs{0}, peakMs{0};
    };
    CounterScan g_counterScan;
    void CaptureLifetimeCounters()
    {
        bool enabled=false;
        {std::scoped_lock lock(g_settingsMutex);enabled=g_displaySettings.at("lifetime_test")!=0||g_displaySettings.at("tips")!=0;}
        if(!enabled){g_counterReadySince={};g_counterScan={};return;}
        if(Clock::now()<g_nextCounterScan)return;
        if(g_counterReadySince==Clock::time_point{}){g_counterReadySince=Clock::now();return;}
        if(Clock::now()-g_counterReadySince<std::chrono::seconds(3))return;
        // Never traverse the entire table in one game-thread task.
        // Keep game-owned reads on the game thread and publish only a completed scan.
        static REL::Relocation<std::uint32_t*> countAddress{RE::ID::MiscStatManager::EntryCount};
        static REL::Relocation<std::uintptr_t*> tableAddress{RE::ID::MiscStatManager::TableBase};
        std::uint32_t count{};std::uintptr_t table{};
        using namespace LSCStatMemory;
        if(!CopyStatBytes(&count,countAddress.get(),sizeof(count))||count==0||count>512||!CopyStatBytes(&table,tableAddress.get(),sizeof(table)))
        {g_counterScan={};g_nextCounterScan=Clock::now()+std::chrono::seconds(15);return;}
        struct CounterName {const char* name;const char* group;};
        static constexpr CounterName catalog[]={
            {"Hours Slept","general"},
            {"Hours Waiting","general"},
            {"Days Passed","general"},
            {"Credits Found","general"},
            {"Most Credits Carried","general"},
            {"Chests Looted","general"},
            {"Food Eaten","general"},
            {"Chems Taken","general"},
            {"Data Slates Read","general"},
            {"Magazines Found","general"},
            {"Speech Successes","general"},
            {"Powers Learned","general"},
            {"People Killed","combat"},
            {"Creatures Killed","combat"},
            {"Robots Killed","combat"},
            {"Turrets Killed","combat"},
            {"Critical Strikes","combat"},
            {"Legendary Enemies Killed","combat"},
            {"Jet Packs Exploded","combat"},
            {"Sneak Attacks","combat"},
            {"Powers Used","combat"},
            {"Zero G Kills","combat"},
            {"Locations Discovered","exploration"},
            {"Locations Explored","exploration"},
            {"Systems Visited","exploration"},
            {"Planets Scanned","exploration"},
            {"Planets Fully Surveyed","exploration"},
            {"Planets Landed On","exploration"},
            {"Flora Fully Scanned","exploration"},
            {"Fauna Fully Scanned","exploration"},
            {"Unique Creatures Scanned","exploration"},
            {"Temples Found","exploration"},
            {"Food Cooked","crafting"},
            {"Drugs Crafted","crafting"},
            {"Items Scrapped","crafting"},
            {"Items Manufactured","crafting"},
            {"Objects Built","crafting"},
            {"Outposts Built","crafting"},
            {"Cargo Links Established","crafting"},
            {"Workshops Unlocked","crafting"},
            {"Quests Completed","quests"},
            {"Activities Completed","quests"},
            {"Main Quests Completed","quests"},
            {"Side Quests Completed","quests"},
            {"Freestar Collective Quests Completed","quests"},
            {"Crimson Fleet Quests Completed","quests"},
            {"United Colonies Quests Completed","quests"},
            {"Ryujin Industries Quests Completed","quests"},
            {"Grav Jumps","ship"},
            {"Ships Sold","ship"},
            {"Ships Painted","ship"},
            {"Ship Modules Built","ship"},
            {"Ships Docked With","ship"},
            {"Stations Docked With","ship"},
            {"Ships Customized","ship"},
            {"Ship Builder Credits Spent","ship"},
            {"Largest Crew Size","ship"},
            {"Max Ships Owned","ship"},
            {"Times Arrested","crime"},
            {"Trespasses","crime"},
            {"Times Caught With Contraband","crime"},
            {"Total Lifetime Bounty","crime"},
            {"Largest Bounty","crime"},
            {"Acts of Piracy","crime"},
            {"Pockets Picked","crime"},
            {"Locks Picked","crime"},
            {"Items Stolen","crime"},
        };
        static const auto lookup=[] {
            std::map<std::string,std::size_t> result;
            for(std::size_t i=0;i<std::size(catalog);++i)result.emplace(NormalizeStatName(catalog[i].name),i);
            return result;
        }();
        if(!g_counterScan.active)
        {
            g_counterScan={};g_counterScan.active=true;
            g_counterScan.table=table;g_counterScan.count=count;g_counterScan.started=Clock::now();
        }
        // A replaced table must not be combined with entries from the previous table.
        if(table!=g_counterScan.table||count!=g_counterScan.count)
        {g_counterScan={};g_counterReadySince=Clock::now();return;}
        const auto sliceStart=Clock::now();
        unsigned processed=0;
        while(g_counterScan.cursor<count && processed<4)
        {
            RE::MiscStatManager::Entry entry{};
            const auto offset=g_counterScan.cursor++;
            if(!CopyStatBytes(&entry,reinterpret_cast<void*>(table+offset*sizeof(entry)),sizeof(entry)))
            {g_counterScan={};g_nextCounterScan=Clock::now()+std::chrono::seconds(15);return;}
            if(entry.value>=0)
            {
                const auto name=NormalizeStatName(StatPoolString(entry.name));
                if(const auto found=lookup.find(name);found!=lookup.end())
                    g_counterScan.pending["counter_"+std::to_string(found->second)]=std::to_string(entry.value);
            }
            ++processed;
            if(Clock::now()-sliceStart>=std::chrono::microseconds(250))break;
        }
        const double elapsed=std::chrono::duration<double,std::milli>(Clock::now()-sliceStart).count();
        g_counterScan.workMs+=elapsed;g_counterScan.peakMs=std::max(g_counterScan.peakMs,elapsed);++g_counterScan.slices;
        if(g_counterScan.cursor<count)return;
        g_counterValues=std::move(g_counterScan.pending);
        g_nextCounterScan=Clock::now()+std::chrono::seconds(15);
        const bool firstScan=g_sessionBaseline.empty();
        g_sessionMilestones.clear();
        struct Milestone {const char* key;const char* singular;const char* plural;};
        static constexpr Milestone milestones[]={
            {"Locations Discovered","location discovered","locations discovered"},
            {"Systems Visited","system visited","systems visited"},
            {"Quests Completed","quest completed","quests completed"},
            {"Planets Fully Surveyed","planet fully surveyed","planets fully surveyed"},
            {"Grav Jumps","grav jump made","grav jumps made"},
            {"Items Manufactured","item manufactured","items manufactured"},
        };
        for(const auto& milestone:milestones)
        {
            const auto index=lookup.find(NormalizeStatName(milestone.key));
            if(index==lookup.end())continue;
            const auto key="counter_"+std::to_string(index->second);
            const auto current=g_counterValues.find(key);
            if(current==g_counterValues.end())continue;
            const auto [baseline,inserted]=g_sessionBaseline.try_emplace(key,current->second);
            if(inserted)continue;
            const auto readCount=[](const std::string& value)
            {
                std::int64_t count{};
                std::from_chars(value.data(),value.data()+value.size(),count);
                return count;
            };
            const auto difference=readCount(current->second)-readCount(baseline->second);
            if(difference<=0)continue;
            if(!g_sessionMilestones.empty())g_sessionMilestones+='\n';
            g_sessionMilestones+=std::format("{} {} this session.",difference,difference==1?milestone.singular:milestone.plural);
        }
        if(firstScan)REX::INFO("TR lifetime capture: {} counters, {} slices, {:.3f} ms work, {:.3f} ms peak slice, {:.1f} ms elapsed.",
            g_counterValues.size(),g_counterScan.slices,g_counterScan.workMs,g_counterScan.peakMs,
            std::chrono::duration<double,std::milli>(Clock::now()-g_counterScan.started).count());
        g_counterScan.active=false;
    }

    void ForgetLifetimeCounters()
    {
        g_counterValues.clear();g_sessionBaseline.clear();g_sessionMilestones.clear();g_counterCharacter.clear();
    }

    // keepCounters: the game's load event also follows ordinary travel, so the last
    // lifetime values stay on screen until the next scan replaces them.
    void ClearSnapshotLocked(std::string status,bool keepCounters=false)
    {
        if(!keepCounters)ForgetLifetimeCounters();
        std::scoped_lock lock(g_mutex);
        if(g_snapshot.ready)REX::INFO("TR snapshot reset: {} ({} lifetime counters kept).",status,g_counterValues.size());
        const auto generation=g_snapshot.generation+1;
        g_snapshot=Snapshot{};
        g_snapshot.generation=generation;
        g_snapshot.status=std::move(status);
        g_uiStats=UIStats{};
        g_fullPanelActive=false;g_counterReadySince={};g_nextCounterScan={};g_counterScan={};
    }

    void ClearSnapshotKeepingCounters(std::string status)
    {
        std::scoped_lock captureLock(g_captureMutex);
        ClearSnapshotLocked(std::move(status),true);
    }

    void CaptureGameplaySnapshot()
    {
#ifdef LSC_DIAGNOSTIC_NO_GAMEPLAY_READS
        return;
#endif
        std::unique_lock captureLock(g_captureMutex,std::try_to_lock);
        if(!captureLock.owns_lock())return;
        const auto now=Clock::now();
        if(now-g_lastAttempt<(g_counterScan.active?std::chrono::milliseconds(16):std::chrono::milliseconds(500)))return;
        g_lastAttempt=now;
        struct SampleTiming
        {
            Clock::time_point start{Clock::now()};
            ~SampleTiming()
            {
                const auto ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
                if(ms>=5.0)REX::WARN("TR gameplay sample took {:.3f} ms (counter scan active: {}).",ms,g_counterScan.active);
            }
        } sampleTiming;
        auto* ui=RE::UI::GetSingleton();
        if(!ui)return;
        // Preserve a pre-transition snapshot; do not traverse live inventory
        // while the loading/fader menu is active.
        if(ui->IsMenuOpen("LoadingMenu")||ui->IsMenuOpen("FaderMenu"))return;
        if(ui->IsMenuOpen("MainMenu"))
        {
            ClearSnapshotLocked("main menu: no gameplay snapshot");
            return;
        }
        auto* player=RE::PlayerCharacter::GetSingleton();
        if(!player||!player->parentCell)return;
        Snapshot next;
        next.ready=true;
        next.status="pre-transition gameplay snapshot";
        next.captured=now;
        if(const auto* name=player->GetDisplayFullName())next.character=name;
        // Kept values belong to one character; drop them when another one loads.
        if(!next.character.empty())
        {
            if(!g_counterCharacter.empty()&&g_counterCharacter!=next.character)
            {ForgetLifetimeCounters();g_counterScan={};g_counterReadySince={};g_nextCounterScan={};}
            g_counterCharacter=next.character;
        }
        CaptureLifetimeCounters();
        next.milestones=g_sessionMilestones;
        for(const auto& [key,value]:g_counterValues)next.extra[key]=value;
        bool first=false;
        {
            std::scoped_lock lock(g_mutex);
            first=!g_snapshot.ready;
            next.sequence=g_snapshot.sequence+1;
            next.generation=g_snapshot.generation;
            g_snapshot=std::move(next);
        }
        if(first)REX::INFO("LSC character snapshot available. Only lifetime counters are collected.");
    }

    struct ControllerDirections { bool left{false},right{false},accept{false},cancel{false}; };
    ControllerDirections ReadControllerDirections()
    {
        // Optional Windows XInput backend; no new redistributable dependency.
        using GetState = DWORD (WINAPI*)(DWORD,XINPUT_STATE*);
        static const GetState getState=[]()->GetState {
            for(const wchar_t* library:{L"xinput1_4.dll",L"xinput1_3.dll",L"xinput9_1_0.dll"})
            {
                const auto module=LoadLibraryExW(library,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
                if(!module)continue;
                const auto function=reinterpret_cast<GetState>(GetProcAddress(module,"XInputGetState"));
                if(function)return function;
                FreeLibrary(module);
            }
            return nullptr;
        }();
        ControllerDirections result;
        if(!getState)return result;
        for(DWORD index=0;index<XUSER_MAX_COUNT;++index)
        {
            XINPUT_STATE state{};
            if(getState(index,&state)!=ERROR_SUCCESS)continue;
            result.accept|=(state.Gamepad.wButtons&XINPUT_GAMEPAD_A)!=0;
            result.cancel|=(state.Gamepad.wButtons&XINPUT_GAMEPAD_B)!=0;
            result.left|=(state.Gamepad.wButtons&XINPUT_GAMEPAD_DPAD_LEFT)!=0;
            result.right|=(state.Gamepad.wButtons&XINPUT_GAMEPAD_DPAD_RIGHT)!=0;
        }
        return result;
    }



    void PollLoadingConfirmationInput()
    {
        bool close = false;
        {
            std::scoped_lock lock(g_settingsMutex, g_confirmationMutex);
            auto& confirmation = g_confirmation;
            if (confirmation.state == Confirmation::idle || confirmation.state == Confirmation::closing)return;

            const bool enabled = g_displaySettings.at("confirm_after_loading") != 0;
            DWORD foregroundProcess = 0;
            GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
            if (enabled && foregroundProcess != GetCurrentProcessId())
            {
                confirmation.state = Confirmation::waitingForRelease;
                confirmation.lastMoviePoll = Clock::now();
                return;
            }

            const bool pressed = (GetAsyncKeyState('E') & 0x8000) != 0 || ReadControllerDirections().accept;
            switch (confirmation.state)
            {
            case Confirmation::waitingForRelease:
                if (!pressed)confirmation.state = Confirmation::readyForPress;
                break;
            case Confirmation::readyForPress:
                if (pressed)confirmation.state = Confirmation::waitingForKeyUp;
                break;
            case Confirmation::waitingForKeyUp:
                close = !pressed;
                break;
            default:
                break;
            }

            // Fail open if the movie stopped rendering and can no longer present the prompt.
            if (close)
                REX::INFO("TR exit confirmation: input accepted.");
            else if (!enabled || !confirmation.fullPanel ||
                     Clock::now() - confirmation.lastMoviePoll > std::chrono::seconds(5))
            {
                close = true;
                REX::INFO("TR exit confirmation: allowing close after the setting or loading panel became inactive.");
            }
            if (close)confirmation.state = Confirmation::closing;
        }
        if (close)
        {
            if (auto* queue = RE::UIMessageQueue::GetSingleton())
                queue->AddMessage(RE::BSFixedString("LoadingMenu"), RE::UI_MESSAGE_TYPE::kHide);
        }
    }

    TransitRandom::Picker g_artworkPicker;
    constexpr std::array kFactionNames{
        "constellation", "crimson-fleet", "freestar-collective", "house-varuun",
        "ryujin-industries", "trackers-alliance", "united-colonies"};
    std::array<std::string, kFactionNames.size()> g_factionWallpaperCycles;

    void PrepareFactionWallpaperCycles(const std::filesystem::path& data)
    {
        const auto folder=data/"Interface"/"TransitReport"/"Defaults";
        for(std::size_t i=0;i<kFactionNames.size();++i)
        {
            const auto cycle=std::string(kFactionNames[i])+"-wallpaper-cycle.swf";
            std::error_code error;
            if(std::filesystem::is_regular_file(folder/cycle,error))
                g_factionWallpaperCycles[i]=cycle;
        }
    }

    class PickArtwork final:public RE::Scaleform::GFx::FunctionHandler {
      void Call(const Params& args) override {
        if(!args.ret||!args.movie||!args.movie->asMovieRoot||!args.args||args.argCount!=2||!args.args[0].IsString()||!args.args[1].IsString())return;
        const std::string key=args.args[0].GetString(),text=args.args[1].GetString();
        if(key.size()==12&&key.starts_with("wallpaper10")&&key.back()>='0'&&key.back()<='6')
        {
            const auto index=static_cast<std::size_t>(key.back()-'0');
            args.movie->asMovieRoot->CreateString(args.ret,g_factionWallpaperCycles[index].c_str());
            return;
        }
        if((key!="theme"&&key!="artwork0"&&key!="artwork1"&&key!="artwork2")||text.size()>16384)return;
        std::vector<std::string> pool;std::size_t start=0;
        while(start<text.size()&&pool.size()<64){const auto end=text.find('|',start);auto value=text.substr(start,end==std::string::npos?end:end-start);if(!value.empty())pool.push_back(value);if(end==std::string::npos)break;start=end+1;}
        const auto selected=g_artworkPicker.Pick(key,pool);
        args.movie->asMovieRoot->CreateString(args.ret,selected.c_str());
      }
    };
    struct SaveDetails
    {
        std::string character, date, time, playtime, location;
        bool selectedFromMainMenu{false};
    };

    std::mutex g_saveDetailsMutex;
    SaveDetails g_pendingSaveDetails;

    // Selection events run on the UI thread while the populated menu is alive.
    SaveDetails ReadSelectedSaveDetails(RE::Scaleform::GFx::Value menuObject)
    {
        SaveDetails details;
        details.selectedFromMainMenu=true;
        using Value=RE::Scaleform::GFx::Value;
        // menuObj is the actual script instance. Root-path strings can refer to
        // the movie container rather than MainMenu's ActionScript object.
        const auto member=[](Value object,const char* path)
        {
            std::string remaining=path;
            std::size_t start=0;
            while(start<remaining.size())
            {
                const auto end=remaining.find('.',start);
                Value next;
                if(!object.IsObject()||!object.GetMember(remaining.substr(start,end-start),&next))return Value{};
                object=std::move(next);
                if(end==std::string::npos)break;
                start=end+1;
            }
            return object;
        };
        const auto text=[&](Value object,const char* path)
        {
            auto value=member(object,path);
            return value.IsString()?std::string(value.GetString()):std::string{};
        };
        auto action=member(menuObject,"MainPanel_mc.currentAction");
        const bool continuing=(action.IsInt()&&action.GetInt()==1)||(action.IsUInt()&&action.GetUInt()==1)||(action.IsNumber()&&action.GetNumber()==1);
        if(continuing)
        {
            auto info=member(menuObject,"LoadPanel_mc.ContinueInfo_mc");
            details.character=text(info,"PlayerName_mc.PlayerName_tf.text");
            details.date=text(info,"SaveDate_mc.text_tf.text");
            details.time=text(info,"SaveTime_mc.text_tf.text");
            details.playtime=TransitReport::FormatSavePlaytime(text(info,"PlayTime_mc.PlayTime_tf.text"));
            details.location=text(info,"Location_mc.Location_tf.text");
        }
        else
        {
            auto entry=member(menuObject,"LoadPanel_mc.LoadList_mc.selectedEntry");
            details.character=text(entry,"sPlayerName");
            details.date=text(entry,"sFileDate");details.time=text(entry,"sFileTime");
            details.location=text(entry,"sLocation");
            details.playtime=TransitReport::FormatSavePlaytime(text(entry,"sPlayTime"));
        }
        REX::INFO("TR save details: mode={} character={} date={} time={} playtime={} location={}",
            continuing?"continue":"selection",!details.character.empty(),!details.date.empty(),
            !details.time.empty(),!details.playtime.empty(),!details.location.empty());
        return details;
    }

    class CaptureSaveSelection final:public RE::Scaleform::GFx::FunctionHandler
    {
        void Call(const Params& args) override
        {
            if(!args.args||args.argCount<1||!args.args[0].IsObject())return;
            using Value=RE::Scaleform::GFx::Value;
            Value target,type;
            if(!args.args[0].GetMember("currentTarget",&target)||!target.IsObject()||
               !args.args[0].GetMember("type",&type)||!type.IsString())return;
            const std::string_view event=type.GetString();
            SaveDetails details;
            if(event=="LoadPanel_EntryPress"||event=="LoadPanel_ConfirmLoad")
                details=ReadSelectedSaveDetails(target);
            else if(event=="MainPanel_EntryPress")
            {
                Value params,action;
                if(args.args[0].GetMember("params",&params)&&params.IsObject()&&params.GetMember("entryAction",&action)&&
                   ((action.IsInt()&&action.GetInt()==1)||(action.IsUInt()&&action.GetUInt()==1)||(action.IsNumber()&&action.GetNumber()==1)))
                    details=ReadSelectedSaveDetails(target);
            }
            std::scoped_lock lock(g_saveDetailsMutex);
            g_pendingSaveDetails=std::move(details);
        }
    };

#ifndef LSC_DIAGNOSTIC_NO_SAVE_SELECTION
    std::atomic_bool g_saveListenersBound{false};

    void BindSaveSelection(RE::IMenu& menu)
    {
        auto* root=menu.uiMovie->asMovieRoot.get();
        auto* handler=new CaptureSaveSelection();
        using Value=RE::Scaleform::GFx::Value;
        Value function;
        root->CreateFunction(&function,handler);handler->Release();
        // Capture before the game's handler can close the main menu.
        unsigned registered=0;
        for(const char* event:{"MainPanel_EntryPress","LoadPanel_EntryPress","LoadPanel_ConfirmLoad","LoadPanel_CancelLoad","MainPanel_CancelAction"})
        {
            Value parameters[5];
            root->CreateString(&parameters[0],event);
            parameters[1]=function;parameters[2]=Value(true);
            parameters[3]=Value(100);parameters[4]=Value(false);
            Value result;
            if(menu.menuObj.Invoke("addEventListener",&result,parameters,5))++registered;
        }
        REX::INFO("TR main menu opened: registered {}/5 save selection listeners.",registered);
    }

    class MainMenuSaveListenerSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
    {
        RE::BSEventNotifyControl ProcessEvent(
            const RE::MenuOpenCloseEvent& event,
            RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
        {
            if(event.opening&&event.menuName=="MainMenu")
            {
                auto* ui=RE::UI::GetSingleton();
                auto menu=ui?ui->GetMenu(event.menuName):RE::Scaleform::Ptr<RE::IMenu>{};
                // Use the live menu in its UI lifecycle callback. Do not queue
                // Movie or GFx references onto an SFSE command-processing task.
                if(menu&&menu->uiMovie&&menu->uiMovie->asMovieRoot&&menu->menuObj.IsObject()&&
                   !g_saveListenersBound.exchange(true))
                    BindSaveSelection(*menu);
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };
    MainMenuSaveListenerSink g_mainMenuSaveListenerSink;
#endif

    class ReadSnapshot final:public RE::Scaleform::GFx::FunctionHandler
    {
        LSCNavigation::State m_navigation;
        std::mutex m_navigationMutex;
        bool m_loadingMenu{false};
        SaveDetails m_saveDetails;
        std::string m_loadingCharacter;
        int m_lastClientLoadMode=-2;
        RE::IMenu* m_fullMenu;
    public:
        explicit ReadSnapshot(RE::IMenu* fullMenu, SaveDetails details):
            m_loadingMenu(fullMenu != nullptr), m_saveDetails(std::move(details)), m_fullMenu(fullMenu) {}
        void Call(const Params& args) override
        {
            if(!args.ret||!args.movie||!args.movie->asMovieRoot)return;
            Snapshot copy;
            UIStats stats;
            std::optional<bool> panelActive;
            {
                std::scoped_lock lock(g_mutex);
                if(args.argCount>0&&args.args&&args.args[0].IsObject())
                {
                    using Value=RE::Scaleform::GFx::Value;
                    Value active;
                    if(m_loadingMenu&&args.args[0].GetMember("panelActive",&active)&&active.IsBoolean())
                        panelActive=g_fullPanelActive=active.GetBoolean();
                    Value character,level,xp,nextXP;
                    const auto number=[](const Value& value)->double
                    {
                        if(value.IsNumber())return value.GetNumber();
                        if(value.IsUInt())return value.GetUInt();
                        if(value.IsInt())return value.GetInt();
                        return -1;
                    };
                    if(args.args[0].GetMember("character",&character)&&character.IsString()&&
                       args.args[0].GetMember("level",&level)&&args.args[0].GetMember("xp",&xp)&&
                       args.args[0].GetMember("nextXP",&nextXP))
                    {
                        const auto l=number(level),x=number(xp),n=number(nextXP);
                        const char* name=character.GetString();
                        if(m_loadingMenu&&name)m_loadingCharacter=name;
                        if(name&&*name&&l>0&&l<100000&&x>=0&&x<1e12&&n>0&&n<1e12)
                            g_uiStats=UIStats{name,l,x,n,g_snapshot.generation,true};
                    }
                }
                copy=g_snapshot;
                stats=g_uiStats;
            }
            auto* root=args.movie->asMovieRoot.get();
            root->CreateObject(args.ret);
            using Value=RE::Scaleform::GFx::Value;
            args.ret->SetMember("ready",Value(copy.ready));
            args.ret->SetMember("creditsAvailable",Value(copy.creditsAvailable));
            args.ret->SetMember("credits",Value(static_cast<double>(copy.credits)));
            args.ret->SetMember("sequence",Value(static_cast<double>(copy.sequence)));
            args.ret->SetMember("generation",Value(static_cast<double>(copy.generation)));
            const bool uiValid=stats.valid&&stats.generation==copy.generation&&stats.character==copy.character;
            args.ret->SetMember("uiStatsAvailable",Value(uiValid));
            bool fullActive=false;
            { std::scoped_lock lock(g_mutex);fullActive=g_fullPanelActive; }
            auto* ui=RE::UI::GetSingleton();
            const bool initialSaveLoad=m_loadingMenu&&m_saveDetails.selectedFromMainMenu;
            args.ret->SetMember("initialSaveLoad",Value(initialSaveLoad));
            if(initialSaveLoad&&args.argCount>0&&args.args&&args.args[0].IsObject())
            {
                Value mode;
                if(args.args[0].GetMember("clientLoadMode",&mode)&&(mode.IsInt()||mode.IsUInt()||mode.IsNumber()))
                {
                    const int current=mode.IsInt()?mode.GetInt():mode.IsUInt()?static_cast<int>(mode.GetUInt()):static_cast<int>(mode.GetNumber());
                    if(current!=m_lastClientLoadMode)
                    {
                        m_lastClientLoadMode=current;
                        REX::INFO("TR initial load: client mode={} (-1 no data, 0 full, 1 spinner-only, 2 minimal), panel active={}",current,fullActive);
                    }
                }
            }
            const bool loadingMenuOpen = ui && ui->IsMenuOpen("LoadingMenu");
            args.ret->SetMember("loadingMenuOpen", Value(loadingMenuOpen));
            bool awaitingConfirmation = false;
            std::uint64_t loadingSession = 0;
            int resolvedFaction = -1;
            if (m_fullMenu)
            {
                std::scoped_lock lock(g_settingsMutex, g_confirmationMutex);
                auto& loading = g_confirmation;
                if (loading.menu == m_fullMenu)
                {
                    awaitingConfirmation = loading.state != Confirmation::idle &&
                                           loading.state != Confirmation::closing;
                    if (panelActive && !awaitingConfirmation)loading.fullPanel = *panelActive;
                    // Save snapshot invalidation and late client data do not end a held full menu.
                    fullActive = loading.fullPanel;
                    loadingSession = loading.session;
                    if (loading.fullPanel && loading.faction < 0)
                    {
                        loading.faction = g_displaySettings.at("theme");
                        if (loading.faction == 8)
                        {
                            const auto choice = g_artworkPicker.Pick("loading-theme", {"1","2","3","4","5","6","7"});
                            loading.faction = choice.front() - '0';
                        }
                    }
                    resolvedFaction = loading.faction;
                    const auto now = Clock::now();
                    loading.lastMoviePoll = now;
                    if (awaitingConfirmation && !loading.promptReported && args.argCount && args.args && args.args[0].IsObject())
                    {
                        Value visible;
                        if (args.args[0].GetMember("confirmationPromptVisible", &visible) &&
                            visible.IsBoolean() && visible.GetBoolean())
                        {
                            loading.promptReported = true;
                            REX::INFO("TR exit confirmation: loading menu displayed the prompt.");
                        }
                    }

                    if (g_loadingAudioAvailable && loadingMenuOpen)
                    {
                        const bool musicEnabled = g_displaySettings.at("loading_music") != 0;
                        if (musicEnabled && loading.fullPanel)
                        {
                            if (loading.musicEligibleSince == Clock::time_point{})loading.musicEligibleSince = now;
                            if (now - loading.musicEligibleSince >= std::chrono::milliseconds(350))
                                loading.musicStarted = true;
                        }
                        else
                        {
                            loading.musicEligibleSince = {};
                        }
                        if (!musicEnabled)loading.musicStarted = false;
                        // Keep the loop running through completion and the confirmation hold.
                        // The close event ends it, even if the movie stops polling first.
                        g_loadingAudio.SetPlaying(loading.musicStarted, g_displaySettings.at("music_volume"),
                                                  static_cast<std::size_t>(resolvedFaction));
                    }
                }
            }
            args.ret->SetMember("awaitingConfirmation", Value(awaitingConfirmation));
            args.ret->SetMember("loadingSession", Value(static_cast<double>(loadingSession)));
            args.ret->SetMember("hideShortPanel", Value(fullActive && loadingMenuOpen));
            args.ret->SetMember("level",Value(uiValid?stats.level:0));
            args.ret->SetMember("xp",Value(uiValid?stats.xp:0));
            args.ret->SetMember("nextXP",Value(uiValid?stats.nextXP:0));
            const auto age=copy.ready?std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-copy.captured).count():-1;
            args.ret->SetMember("ageMs",Value(static_cast<double>(age)));
            const auto setString=[&](const char* key,const std::string& text)
            {
                Value value;
                root->CreateString(&value,text.c_str());
                args.ret->SetMember(key,value);
            };
            if(m_loadingMenu&&!copy.ready&&!m_saveDetails.character.empty()&&m_saveDetails.character==m_loadingCharacter)
            {
                setString("saveDate",m_saveDetails.date);setString("saveTime",m_saveDetails.time);
                setString("savePlaytime",m_saveDetails.playtime);setString("saveLocation",m_saveDetails.location);
            }
            if(m_loadingMenu&&m_saveDetails.character.empty()&&copy.ready&&
               !m_loadingCharacter.empty()&&copy.character==m_loadingCharacter)
                setString("sessionMilestones",copy.milestones);
            for(const auto& [key,text]:copy.extra)setString(("stat_"+key).c_str(),text);
            setString("artworkBadgeFiles",TransitArtwork::manifest(0));
            setString("artworkIndicatorFiles",TransitArtwork::manifest(1));
            setString("artworkWallpaperFiles",TransitArtwork::manifest(2));
            // Read the OS clock at each UI request, even before gameplay is ready.
            SYSTEMTIME local{};
            GetLocalTime(&local);
            setString("pcTime24",std::format("{:02}:{:02}",local.wHour,local.wMinute));
            setString("pcTime12",std::format("{}:{:02} {}",local.wHour%12?local.wHour%12:12,local.wMinute,local.wHour>=12?"PM":"AM"));
            Value display;
            root->CreateObject(&display);
            {
                std::scoped_lock lock(g_settingsMutex);
                const auto themed=TransitTheme::ForDisplay(g_displaySettings, resolvedFaction);
                for(const auto& [key,value]:themed)display.SetMember(key.c_str(),Value(value));
                args.ret->SetMember("settingsReady",Value(g_settingsReady));
            }
            args.ret->SetMember("settings",display);
            DWORD foregroundProcess=0;
            const bool menuActive=m_loadingMenu&&fullActive&&loadingMenuOpen&&!ui->IsMenuOpen("Console");
            if(menuActive)GetWindowThreadProcessId(GetForegroundWindow(),&foregroundProcess);
            const bool active=menuActive&&foregroundProcess==GetCurrentProcessId();
            {
                std::scoped_lock lock(m_navigationMutex);
                const auto controller=active?ReadControllerDirections():ControllerDirections{};
                const bool left=active&&((GetAsyncKeyState('A')&0x8000)!=0||controller.left);
                const bool right=active&&((GetAsyncKeyState('D')&0x8000)!=0||controller.right);
                const auto offset=m_navigation.Update(active,left,right);
                args.ret->SetMember("pageOffset",Value(static_cast<double>(offset)));
            }
            setString("character",copy.character);
            setString("location",copy.location);
            setString("status",copy.status);
            setString("counterStatus",!copy.ready ? "WAITING FOR GAMEPLAY" : copy.extra.contains("counter_12") ? "CAPTURED" : "WAITING / NO CAPTURE");
            setString("version",TR_VERSION);
        }
    };

    void OnMenuCreated(RE::IMenu* menu)
    {
        const char* name=menu?menu->GetName():nullptr;
#ifndef LSC_DIAGNOSTIC_NO_SAVE_SELECTION
        if(name&&std::string_view(name)=="MainMenu")
        {
            std::scoped_lock lock(g_saveDetailsMutex);
            g_pendingSaveDetails={};
            g_saveListenersBound=false;
        }
#endif
        if(name&&g_useGameplaySettings&&(std::string_view(name)=="PauseMenu"||std::string_view(name)=="MainMenu"))
        {BindGameplayBridge(menu);return;}
        if(!name||(std::string_view(name)!="LoadingMenu"&&std::string_view(name)!="FaderMenu"))return;
        if(!menu->uiMovie||!menu->uiMovie->asMovieRoot)
        {
            REX::WARN("LSC LoadingMenu movie/root was unavailable during the creation callback.");
            return;
        }
        if(std::string_view(name)=="LoadingMenu")
        {std::scoped_lock lock(g_mutex);g_fullPanelActive=false;}
        const bool full=std::string_view(name)=="LoadingMenu";
        SaveDetails details;
        if(full)
        {
            std::scoped_lock lock(g_saveDetailsMutex);
            details=std::move(g_pendingSaveDetails);g_pendingSaveDetails={};
            REX::INFO("TR loading save details cached: {}",!details.character.empty());
        }
        auto* handler=new ReadSnapshot(full ? menu : nullptr,std::move(details));
        RE::Scaleform::GFx::Value function;
        menu->uiMovie->asMovieRoot->CreateFunction(&function,handler);
        handler->Release();
        const auto bind=[&](RE::Scaleform::GFx::Value& object,const char* path)
        {
            if(!object.IsObject())return false;
            RE::Scaleform::GFx::Value slot;
            if(!object.GetMember("LSCNativeGetSnapshot",&slot))return false;
            const bool bound=object.SetMember("LSCNativeGetSnapshot",function);
            auto* picker=new PickArtwork();RE::Scaleform::GFx::Value pickerFunction;
            menu->uiMovie->asMovieRoot->CreateFunction(&pickerFunction,picker);picker->Release();
            object.SetMember("LSCNativePickArtwork",pickerFunction);
            REX::INFO("LSC LoadingMenu binding at {}: {}",path,bound);
            return bound;
        };
        if(bind(menu->menuObj,"menuObj"))return;
        for(const char* path:{menu->GetRootPath(),"root","_root"})
        {
            if(!path||!*path)continue;
            RE::Scaleform::GFx::Value object;
            if(menu->uiMovie->asMovieRoot->GetVariable(&object,path)&&bind(object,path))return;
        }
        REX::WARN("LSC menu has no accessible native bridge slot. Reinstall Transit Report with Replace so loadingmenu.swf and fadermenu.swf match this plugin. Root path: {}",menu->GetRootPath()?menu->GetRootPath():"null");
    }

    class LoadSink final:public RE::BSTEventSink<RE::TESLoadGameEvent>
    {
        RE::BSEventNotifyControl ProcessEvent(const RE::TESLoadGameEvent&,RE::BSTEventSource<RE::TESLoadGameEvent>*) override
        {
            ClearSnapshotKeepingCounters("load event: waiting for fresh gameplay snapshot");
            return RE::BSEventNotifyControl::kContinue;
        }
    };
    LoadSink g_loadSink;

    void OnSFSEMessage(SFSE::MessagingInterface::Message* message)
    {
        if(!message)return;

        if(message->type!=SFSE::MessagingInterface::kPostPostLoad||g_started)return;
        g_started=true;
#ifdef LSC_DIAGNOSTIC_NO_GAMEPLAY_READS
        REX::WARN("Transit Report {} DIAGNOSTIC: all gameplay and lifetime-counter sampling disabled.",TR_VERSION);
#else
        REX::INFO("Transit Report {}: normal lifetime capture; optional loading confirmation; settings backend selected by installer.",TR_VERSION);
#endif
        InitializeSettingsBackend();
#ifdef LSC_DIAGNOSTIC_NO_SAVE_SELECTION
        REX::WARN("TR diagnostic: main-menu save selection listeners disabled.");
#endif

        if(auto* ui=RE::UI::GetSingleton())
        {
#ifndef LSC_DIAGNOSTIC_NO_SAVE_SELECTION
            ui->RegisterSink(&g_mainMenuSaveListenerSink);
#endif
            ui->RegisterSink(&g_loadingMenuCloseSink);
            REL::Relocation<std::uintptr_t> loadingMenuVtable{RE::VTABLE::LoadingMenu[0]};
            g_originalLoadingMessage = loadingMenuVtable.write_vfunc(0x08, ProcessLoadingMessage);
            const auto audio = TRGameDirectory()/L"Data"/L"Interface"/L"TransitReport"/L"Audio";
            TransitReport::LoadingAudio::Paths tracks;
            static_assert(TransitReport::LoadingAudio::kTrackCount == kFactionNames.size() + 1);
            tracks[0] = audio/L"Far Horizon.wav";
            for (std::size_t index = 0; index < kFactionNames.size(); ++index)
                tracks[index + 1] = audio/L"Factions"/(std::string(kFactionNames[index]) + ".wav");
            const auto ready = g_loadingAudio.Prepare(tracks);
            g_loadingAudioAvailable = ready != 0;
            REX::INFO("TR loading music: {}/{} tracks ready.", ready, tracks.size());
        }

        if(auto* source=RE::TESLoadGameEvent::GetEventSource())source->RegisterSink(&g_loadSink);
        SFSE::GetTaskInterface()->AddPermanentTask(CaptureGameplaySnapshot);
        SFSE::GetTaskInterface()->AddPermanentTask(PollLoadingConfirmationInput);
        REX::INFO("TR snapshot sampler: 500 ms idle; incremental lifetime scan, max four entries / 250 us target per task. No save or inventory writes.");
    }
}

SFSE_PLUGIN_LOAD(const SFSE::LoadInterface* sfse)
{
    if(!sfse)return false;
    // Open the log first so an unsupported game version leaves an explanation.
    // Init reads no game addresses, so it is safe on any runtime.
    SFSE::Init(sfse,{.logName="LSCNativeBridge"});
    if(const auto runtime=sfse->RuntimeVersion();runtime!=kRuntime)
    {
        REX::CRITICAL("Transit Report {} supports Starfield {} only; this game is {}. The plugin is not loaded.",
            TR_VERSION,kRuntime.string(),runtime.string());
        return false;
    }
    const auto preferences=TRPreferencePath();
    const auto artwork=preferences.empty()?std::filesystem::path{}:preferences.parent_path()/L"Artwork";
    const auto data=TRGameDirectory()/L"Data";
    PrepareFactionWallpaperCycles(data);
    for(const auto& result:TransitArtwork::prepare(data,artwork))
        REX::INFO("Transit Report artwork {}: {}",result.kind,result.status);
    auto* menu=SFSE::GetMenuInterface();
    auto* tasks=SFSE::GetTaskInterface();
    auto* messaging=SFSE::GetMessagingInterface();
    if(!menu||!tasks||!messaging)return false;
    menu->Register(OnMenuCreated);
    messaging->RegisterListener(OnSFSEMessage);
    REX::INFO("Transit Report {} loaded for Starfield {}. Reads game data only; never writes saves.",TR_VERSION,kRuntime.string());
    return true;
}



