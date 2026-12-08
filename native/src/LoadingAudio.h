#pragma once

#include <Windows.h>
#include <xaudio2.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string_view>
#include <vector>

namespace TransitReport
{
    class LoadingAudio
    {
    public:
        static constexpr std::size_t kTrackCount = 8;
        using Paths = std::array<std::filesystem::path, kTrackCount>;

        std::size_t Prepare(const Paths& paths)
        {
            std::scoped_lock lock(m_mutex);
            if (FAILED(XAudio2Create(&m_engine)) ||
                FAILED(m_engine->CreateMasteringVoice(&m_master)))
                return 0;
            std::size_t ready = 0;
            for (std::size_t index = 0; index < paths.size(); ++index)
                ready += PrepareTrack(m_tracks[index], paths[index]);
            return ready;
        }

        void SetPlaying(bool play, int volumePercent = 100, std::size_t index = 0)
        {
            std::scoped_lock lock(m_mutex);
            if (index >= m_tracks.size() || !m_tracks[index].ready)
                index = 0;
            auto& track = m_tracks[index];
            if (m_playing && (!play || !track.ready || m_current != index))
            {
                if (FAILED(m_tracks[m_current].voice->Stop()))
                    return;
                m_playing = false;
            }
            if (!play || !track.ready)
                return;
            if (volumePercent != track.volumePercent &&
                SUCCEEDED(track.voice->SetVolume(kBaseVolume * (static_cast<float>(volumePercent) / 100.0f))))
                track.volumePercent = volumePercent;
            if (!m_playing && SUCCEEDED(track.voice->Start()))
            {
                m_current = index;
                m_playing = true;
            }
        }

        // Lives for the whole game session and is deliberately never destroyed.
        // Tearing XAudio2 down during process exit can hang the game on quit.
        LoadingAudio() = default;
        LoadingAudio(const LoadingAudio&) = delete;
        LoadingAudio& operator=(const LoadingAudio&) = delete;

    private:
        static constexpr float kBaseVolume = 0.1546875f;
        struct Track
        {
            std::vector<BYTE> pcm;
            IXAudio2SourceVoice* voice{};
            int volumePercent{100};
            bool ready{};
        };

        bool PrepareTrack(Track& track, const std::filesystem::path& path)
        {
            std::ifstream file(path, std::ios::binary);
            // The installer supplies a canonical 24 kHz, 16-bit stereo PCM WAV.
            constexpr std::array<unsigned char, 16> expectedFormat{
                1, 0, 2, 0, 0xC0, 0x5D, 0, 0, 0, 0x77, 1, 0, 4, 0, 16, 0};
            std::array<unsigned char, 44> header{};
            if (!file.read(reinterpret_cast<char*>(header.data()), header.size()) ||
                std::string_view(reinterpret_cast<const char*>(header.data()), 4) != "RIFF" ||
                std::string_view(reinterpret_cast<const char*>(header.data() + 8), 8) != "WAVEfmt " ||
                header[16] != 16 || header[17] || header[18] || header[19] ||
                !std::equal(expectedFormat.begin(), expectedFormat.end(), header.begin() + 20) ||
                std::string_view(reinterpret_cast<const char*>(header.data() + 36), 4) != "data")
                return false;
            const auto bytes = std::uint32_t(header[40]) | (std::uint32_t(header[41]) << 8) |
                               (std::uint32_t(header[42]) << 16) | (std::uint32_t(header[43]) << 24);
            if (bytes == 0 || bytes > 8 * 1024 * 1024 || bytes % 4 != 0)
                return false;
            track.pcm.resize(bytes);
            if (!file.read(reinterpret_cast<char*>(track.pcm.data()), bytes))
                return false;
            WAVEFORMATEX format{WAVE_FORMAT_PCM, 2, 24000, 96000, 4, 16, 0};
            if (FAILED(m_engine->CreateSourceVoice(&track.voice, &format)))
                return false;
            XAUDIO2_BUFFER buffer{};
            buffer.AudioBytes = bytes;
            buffer.pAudioData = track.pcm.data();
            buffer.LoopCount = XAUDIO2_LOOP_INFINITE;
            track.ready = SUCCEEDED(track.voice->SetVolume(kBaseVolume)) &&
                          SUCCEEDED(track.voice->SubmitSourceBuffer(&buffer));
            return track.ready;
        }

        std::mutex m_mutex;
        std::array<Track, kTrackCount> m_tracks;
        std::size_t m_current{0};
        IXAudio2* m_engine{};
        IXAudio2MasteringVoice* m_master{};
        bool m_playing{};
    };
}
