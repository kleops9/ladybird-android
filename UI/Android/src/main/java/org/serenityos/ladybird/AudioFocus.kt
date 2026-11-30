/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

package org.serenityos.ladybird

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.os.Handler
import android.os.Looper
import androidx.core.content.ContextCompat

/**
 * Takes turns with other apps that play sound. While media plays in a tab, the app holds Android's audio focus, which has
 * other apps pause. When another app or a call takes the focus, the tabs pause, and they resume if the focus comes back.
 * They also pause when headphones are unplugged, so that their sound doesn't continue on the speaker.
 */
class AudioFocus(private val context: Context, private val pauseAll: (resumeLater: Boolean) -> Unit, private val resumePaused: () -> Unit) {
    private val audioManager = context.getSystemService(AudioManager::class.java)
    private val handler = Handler(Looper.getMainLooper())

    private var isPlaying = false
    private var hasFocus = false
    /** Whether something has the focus for a while, such as a call, after which it comes back. */
    private var isWaitingForFocus = false
    private var isListeningForNoise = false

    private val request = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
        .setAudioAttributes(
            AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_MEDIA)
                .setContentType(AudioAttributes.CONTENT_TYPE_MOVIE)
                .build()
        )
        .setOnAudioFocusChangeListener({ onFocusChange(it) }, handler)
        .build()

    private val noiseReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            if (intent.action == AudioManager.ACTION_AUDIO_BECOMING_NOISY)
                pauseAll(false)
        }
    }

    // Going from one video to the next stops playing for a moment, for which the focus is kept.
    private val abandonIfStillPaused = Runnable {
        if (!isPlaying && !isWaitingForFocus)
            abandon()
    }

    fun onPlayingChanged(playing: Boolean) {
        isPlaying = playing
        handler.removeCallbacks(abandonIfStillPaused)
        if (!playing) {
            handler.postDelayed(abandonIfStillPaused, ABANDON_DELAY_MILLIS)
            return
        }
        if (hasFocus)
            return
        isWaitingForFocus = false
        if (audioManager.requestAudioFocus(request) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED) {
            hasFocus = true
            listenForNoise(true)
        } else {
            // Such as during a call.
            pauseAll(false)
        }
    }

    fun abandon() {
        handler.removeCallbacks(abandonIfStillPaused)
        audioManager.abandonAudioFocusRequest(request)
        hasFocus = false
        isWaitingForFocus = false
        listenForNoise(false)
    }

    private fun onFocusChange(change: Int) {
        when (change) {
            AudioManager.AUDIOFOCUS_GAIN -> {
                hasFocus = true
                if (isWaitingForFocus) {
                    isWaitingForFocus = false
                    resumePaused()
                }
                // There may be nothing left to resume.
                handler.removeCallbacks(abandonIfStillPaused)
                handler.postDelayed(abandonIfStillPaused, ABANDON_DELAY_MILLIS)
            }
            AudioManager.AUDIOFOCUS_LOSS_TRANSIENT -> {
                hasFocus = false
                isWaitingForFocus = true
                pauseAll(true)
            }
            AudioManager.AUDIOFOCUS_LOSS -> {
                pauseAll(false)
                abandon()
            }
            // A short sound, such as a notification's, that can play over the tabs' (AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK).
            else -> {}
        }
    }

    private fun listenForNoise(listen: Boolean) {
        if (listen == isListeningForNoise)
            return
        isListeningForNoise = listen
        if (listen)
            ContextCompat.registerReceiver(context, noiseReceiver, IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY), ContextCompat.RECEIVER_NOT_EXPORTED)
        else
            context.unregisterReceiver(noiseReceiver)
    }

    private companion object {
        const val ABANDON_DELAY_MILLIS = 2000L
    }
}
