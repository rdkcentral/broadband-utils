/*
 * If not stated otherwise in this file or this component's LICENSE file the
 * following copyright and licenses apply:
 *
 * Copyright 2025 RDK Management
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
*/

/**
 * @file button_callback.c
 * @brief Implementation of button callback functionality
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <syslog.h>
#include "../include/button_callback.h"
#include "../include/utils.h"

#include <rbus.h>
#include <pthread.h>
#include <unistd.h>

pthread_mutex_t wps_mutex = PTHREAD_MUTEX_INITIALIZER;

#ifdef UWM_CTRL_WPS_SUPPORT
/* Held for a whole window and for every close sequence, so they never overlap. */
pthread_mutex_t onboarding_mutex = PTHREAD_MUTEX_INITIALIZER;

#define ONBOARDING_WINDOW_SECONDS 120
#define ONBOARDING_SHUTDOWN_CLOSE_ATTEMPTS 3
#endif // UWM_CTRL_WPS_SUPPORT

#define WPS_DELAY 60 // 60 seconds delay between presses

static bool set_wps_pbc_bool(rbusHandle_t handle, const char *param, bool value)
{
    rbusError_t err;

    pthread_mutex_lock(&wps_mutex);
    err = rbus_setBoolean(handle, param, value);
    pthread_mutex_unlock(&wps_mutex);

    if (err != RBUS_ERROR_SUCCESS) {
        log_message(LOG_ERR, "Failed to set %s=%s: %d", param, value ? "true" : "false", err);
        return false;
    }

    return true;
}

#ifdef UWM_CTRL_WPS_SUPPORT
static bool open_onboarding_vaps(rbusHandle_t handle)
{
    bool ok = true;

    ok &= set_wps_pbc_bool(handle, "Device.WiFi.AccessPoint.6.WPS.Enable", true);
    ok &= set_wps_pbc_bool(handle, "Device.WiFi.SSID.6.Enable", true);
    ok &= set_wps_pbc_bool(handle, "Device.WiFi.AccessPoint.6.Enable", true);
    ok &= set_wps_pbc_bool(handle, "Device.WiFi.AccessPoint.6.WPS.X_CISCO_COM_ActivatePushButton", true);
    ok &= set_wps_pbc_bool(handle, "Device.WiFi.ApplyAccessPointSettings", true);
    return ok;
}

static bool close_onboarding_vaps(rbusHandle_t handle)
{
    bool ok = true;

    /* Cancel is best-effort: HAL rejects it when no PBC session is active. */
    (void)set_wps_pbc_bool(handle, "Device.WiFi.AccessPoint.6.WPS.X_CISCO_COM_CancelSession", true);
    ok &= set_wps_pbc_bool(handle, "Device.WiFi.AccessPoint.6.WPS.Enable", false);
    ok &= set_wps_pbc_bool(handle, "Device.WiFi.AccessPoint.6.Enable", false);
    ok &= set_wps_pbc_bool(handle, "Device.WiFi.SSID.6.Enable", false);
    ok &= set_wps_pbc_bool(handle, "Device.WiFi.ApplyAccessPointSettings", true);
    return ok;
}

static bool close_onboarding_vaps_retry()
{
    unsigned int attempt = 0;

    while(1) {
        rbusHandle_t handle = NULL;
        bool ok = false;

        attempt++;
        if (rbus_open(&handle, "wps_onboarding_teardown") == RBUS_ERROR_SUCCESS) {
            ok = close_onboarding_vaps(handle);
            rbus_close(handle);
        } else {
            log_message(LOG_ERR, "Unable to open RBus for onboarding teardown");
        }

        if (ok) {
            return true;
        }
        if (attempt >= ONBOARDING_SHUTDOWN_CLOSE_ATTEMPTS) {
            log_message(LOG_ERR, "Onboarding teardown failed after %d attempts", ONBOARDING_SHUTDOWN_CLOSE_ATTEMPTS);
            return false;
        }

        log_message(LOG_ERR, "Onboarding teardown incomplete; retrying");
        sleep(1);
    }
}

/* Open the onboarding VAPs, keep them open for the window, then disable them. */
static bool run_onboarding_window(rbusHandle_t handle)
{
    bool opened;

    if (pthread_mutex_trylock(&onboarding_mutex) != 0) {
        log_message(LOG_INFO, "Onboarding window or cleanup already running; ignoring press");
        return false;
    }

    opened = open_onboarding_vaps(handle);
    if (opened) {
        log_message(LOG_INFO, "Onboarding VAPs opened for %d seconds", ONBOARDING_WINDOW_SECONDS);

        sleep(ONBOARDING_WINDOW_SECONDS);
        log_message(LOG_INFO, "WPS onboarding window ended");
    } else {
        log_message(LOG_ERR, "Failed to open onboarding VAPs; tearing down");
    }

    (void)close_onboarding_vaps_retry();
    pthread_mutex_unlock(&onboarding_mutex);
    return opened;
}
#endif // UWM_CTRL_WPS_SUPPORT

void cleanup_onboarding_vaps(void)
{
#if defined UWM_CTRL_WPS_SUPPORT
    pthread_mutex_lock(&onboarding_mutex);
    (void)close_onboarding_vaps_retry();
    pthread_mutex_unlock(&onboarding_mutex);
#endif
}

void set_wps_push_button(rbusHandle_t handle, const char* param) {
    bool err = set_wps_pbc_bool(handle, param, true);

    if (!err) {
        log_message(LOG_ERR, "Failed to set %s", param);
    } else {
        log_message(LOG_INFO, "Successfully set %s.", param);
    }
}

// The active callback function
static button_callback event_callback = default_button_callback;

void default_button_callback(const char *device, int button_code, int value) {
    const char *action = (value == 1) ? "PRESSED" : (value == 0) ? "RELEASED" : "REPEATED";
    
    log_message(LOG_INFO, "Device: %s, Button %d %s", 
           device, button_code, action);

    rbusHandle_t handle = NULL;
    rbusError_t err;
    char button_name[32];

    /* Act on the press only, so its release or autorepeat does not start another cycle. */
    if (value != 1) {
        return;
    }

    snprintf(button_name, sizeof(button_name), "wps_button_%d", button_code);

    // Initialize RBus
    //err = rbus_open(&handle, "wps_push_button");
    err = rbus_open(&handle, button_name);
    if (err != RBUS_ERROR_SUCCESS) {
        log_message(LOG_ERR, "Failed to initialize RBus: %d", err);
        return;
    }

#ifdef UWM_EXT_WPS_SUPPORT
    log_message(LOG_INFO, "WPS button pressed on device %s - triggering extender station WPS", device);
    set_wps_push_button(handle, "Device.WiFi.AccessPoint.16.WPS.X_CISCO_COM_ActivatePushButton");
    sleep(WPS_DELAY);
#elif defined UWM_CTRL_WPS_SUPPORT
    log_message(LOG_INFO, "WPS button pressed on device %s - opening dedicated onboarding VAPs", device);
    if (!run_onboarding_window(handle)) {
        log_message(LOG_ERR, "Onboarding window did not run");
    }
#else
    log_message(LOG_INFO, "WPS button pressed on device %s - triggering WPS action for 2G", device);
    set_wps_push_button(handle, "Device.WiFi.AccessPoint.1.WPS.X_CISCO_COM_ActivatePushButton");

    // Set WPS Push Button for Access Point 2
    log_message(LOG_INFO, "WPS button pressed on device %s - triggering WPS action for 5G", device);
    set_wps_push_button(handle, "Device.WiFi.AccessPoint.2.WPS.X_CISCO_COM_ActivatePushButton");
    sleep(WPS_DELAY);
#endif
    // Close RBus
    rbus_close(handle);
}

void custom_wps_button_callback(const char *device, int button_code, int value) {
    // Check if the button code matches what we're looking for
    // Button codes: KEY_WPS_BUTTON (0x211) or BTN_0 (0x100)
    if (button_code == 0x211 || button_code == 0x100) {
        if (value == 1) { // Button pressed
            log_message(LOG_INFO, "WPS button pressed on device %s - triggering WPS action", device);
            
            // Here you would add code to trigger the actual WPS functionality
            system("echo 'WPS button pressed' >> /tmp/wps_events.log");
        }
    } else {
        // For other buttons, use the default behavior
        default_button_callback(device, button_code, value);
    }
}

void register_button_callback(button_callback callback) {
    if (callback != NULL) {
        event_callback = callback;
    } else {
        event_callback = default_button_callback;
    }
}

button_callback get_button_callback(void) {
    return event_callback;
}
