#include <mod/amlmod.h>
#include <aml-psdk/game_sa/Events.h>
#include <aml-psdk/game_sa/entity/PlayerPed.h>
#include <aml-psdk/game_sa/entity/Vehicle.h>
#include <aml-psdk/game_sa/engine/PointLights.h>
#include <aml-psdk/game_sa/engine/RsGlobal.h>
#include <aml-psdk/game_sa/engine/Sprite2d.h>
#include <aml-psdk/gta_base/Rect.h>
#include <aml-psdk/gta_base/RGBA.h>

#include "LightMode.h"

MYMOD(net.jhonny.vehiclelights, Vehicle Lights Controller, 0.1.0, Jhonny)

namespace {
    LightMode g_mode = LightMode::Low;
    CVehicle* g_lastVehicle = nullptr;

    constexpr float kButtonSize = 43.0f;
    constexpr float kGap = 7.0f;
    constexpr float kRightMargin = 14.0f;
    constexpr float kBottomMargin = 18.0f;

    CPlayerPed* GetPlayerInVehicle() {
        CPlayerPed* player = FindPlayerPed(-1);
        if (!player || !player->bInVehicle || !player->m_pVehicle) return nullptr;
        return player;
    }

    void AddAuxiliaryHeadlights(CVehicle* vehicle) {
        if (!vehicle || !vehicle->GetMatrix()) return;
        if (g_mode != LightMode::High && g_mode != LightMode::Fog) return;

        // Use the game's documented point-light API rather than fixed addresses.
        // Vehicle matrix axes are used to place one light at each headlamp.
        const CVector position = vehicle->GetPosition();
        const CVector right = vehicle->GetRight();
        const CVector forward = vehicle->GetForward();
        const CVector up = vehicle->GetUp();
        const float lateral = 0.42f;
        const float forwardOffset = 1.55f;
        const float height = 0.48f;
        const float range = (g_mode == LightMode::High) ? 72.0f : 27.0f;
        const float intensity = (g_mode == LightMode::High) ? 1.15f : 0.72f;
        const CVector direction = forward;

        const CVector leftLamp = position - right * lateral + forward * forwardOffset + up * height;
        const CVector rightLamp = position + right * lateral + forward * forwardOffset + up * height;

        // FOG mode uses a shorter, softer light with the engine fog contribution.
        const u8 fog = (g_mode == LightMode::Fog) ? FOGEFF_ON : FOGEFF_OFF;
        CPointLights::AddLight(PLTYPE_SPOTLIGHT, leftLamp, direction, range,
            intensity, intensity, intensity, fog, false, vehicle);
        CPointLights::AddLight(PLTYPE_SPOTLIGHT, rightLamp, direction, range,
            intensity, intensity, intensity, fog, false, vehicle);
    }

    void ApplyMode(CVehicle* vehicle) {
        if (!vehicle) return;

        // Android PSDK CVehicle declares m_nOverrideLights:
        // 0 = normal game behavior, 1 = force vehicle lights OFF, 2 = force ON.
        // Use the engine override as well as bLightsOn so the vehicle-light
        // renderer receives an explicit request instead of only a status bit.
        if (g_mode == LightMode::Off) {
            vehicle->m_nOverrideLights = 1;
            vehicle->bLightsOn = false;
        } else {
            vehicle->m_nOverrideLights = 2;
            vehicle->bLightsOn = true;
        }
    }

    void SetMode(LightMode mode) {
        CPlayerPed* player = GetPlayerInVehicle();
        if (!player) return;
        g_mode = mode;
        g_lastVehicle = player->m_pVehicle;
        ApplyMode(g_lastVehicle);
    }

    bool Hit(float x, float y, float left, float top, float size) {
        return x >= left && x <= left + size && y >= top && y <= top + size;
    }

    void DrawButton(float x, float y, const CRGBA& color, bool selected) {
        const CRGBA border(15, 20, 25, 210);
        const CRGBA fill = selected ? color : CRGBA(
            static_cast<unsigned char>(color.r * 0.48f),
            static_cast<unsigned char>(color.g * 0.48f),
            static_cast<unsigned char>(color.b * 0.48f), 210);
        CRect outer(x - 2.0f, y + kButtonSize + 2.0f, x + kButtonSize + 2.0f, y - 2.0f);
        CRect inner(x, y + kButtonSize, x + kButtonSize, y);
        CSprite2d::DrawRect(outer, border);
        CSprite2d::DrawRect(inner, fill);

        // Simple headlamp glyph: housing and five beam bars.
        const CRGBA glyph(245, 248, 250, 245);
        CRect housing(x + 24.0f, y + 13.0f, x + 37.0f, y + 35.0f);
        CSprite2d::DrawRect(housing, glyph);
        for (int i = 0; i < 4; ++i) {
            float yy = y + 14.0f + i * 6.0f;
            CRect beam(x + 8.0f, yy + 2.0f, x + 20.0f, yy);
            CSprite2d::DrawRect(beam, glyph);
        }
    }

    void DrawControls() {
        CPlayerPed* player = GetPlayerInVehicle();
        if (!player) return;

        const float sw = static_cast<float>(RsGlobal.maximumWidth);
        const float sh = static_cast<float>(RsGlobal.maximumHeight);
        if (sw <= 0.0f || sh <= 0.0f) return;

        const float scale = sh / 448.0f;
        const float size = kButtonSize * scale;
        const float gap = kGap * scale;
        const float right = sw - kRightMargin * scale;
        const float y = sh - (kBottomMargin * scale) - size;
        const float x4 = right - size;
        const float x3 = x4 - gap - size;
        const float x2 = x3 - gap - size;
        const float x1 = x2 - gap - size;

        DrawButton(x1, y, CRGBA(20, 220, 75, 235), g_mode == LightMode::Low);
        DrawButton(x2, y, CRGBA(205, 210, 215, 235), g_mode == LightMode::Off);
        DrawButton(x3, y, CRGBA(20, 145, 245, 235), g_mode == LightMode::High);
        DrawButton(x4, y, CRGBA(35, 190, 210, 235), g_mode == LightMode::Fog);
    }

    void HandleTouch(int actionType, int trackNum, int x, int y) {
        (void)trackNum;
        if (actionType != 0) return; // Android ACTION_DOWN only.
        CPlayerPed* player = GetPlayerInVehicle();
        if (!player) return;

        const float sw = static_cast<float>(RsGlobal.maximumWidth);
        const float sh = static_cast<float>(RsGlobal.maximumHeight);
        if (sw <= 0.0f || sh <= 0.0f) return;

        const float scale = sh / 448.0f;
        const float size = kButtonSize * scale;
        const float gap = kGap * scale;
        const float right = sw - kRightMargin * scale;
        const float top = sh - (kBottomMargin * scale) - size;
        const float x4 = right - size;
        const float x3 = x4 - gap - size;
        const float x2 = x3 - gap - size;
        const float x1 = x2 - gap - size;

        const float tx = static_cast<float>(x);
        const float ty = static_cast<float>(y);
        if (Hit(tx, ty, x1, top, size)) SetMode(LightMode::Low);
        else if (Hit(tx, ty, x2, top, size)) SetMode(LightMode::Off);
        else if (Hit(tx, ty, x3, top, size)) SetMode(LightMode::High);
        else if (Hit(tx, ty, x4, top, size)) SetMode(LightMode::Fog);
    }
}

ON_MOD_LOAD() {
    Events::drawHudEvent += []() { DrawControls(); };
    Events::touchScreenEvent += [](int actionType, int trackNum, int x, int y) {
        HandleTouch(actionType, trackNum, x, y);
    };
    Events::gameProcessEvent += []() {
        CPlayerPed* player = GetPlayerInVehicle();
        if (!player) {
            g_lastVehicle = nullptr;
            return;
        }
        CVehicle* current = player->m_pVehicle;
        if (current != g_lastVehicle) {
            g_lastVehicle = current;
            g_mode = current->bLightsOn ? LightMode::Low : LightMode::Off;
        }
        ApplyMode(current);
        AddAuxiliaryHeadlights(current);
    };
}
