import QtQuick

// Who is flying: the pointer, a game controller or, when both rest, an
// autopilot that keeps the scene moving. Everything is already smoothed, so a
// scene reads the values and never asks where they come from.
//
//   Pointer     steers; a click on the desktop fires; the wheel boosts
//   Controller  left stick steers, right stick orbits, RT boosts, LT brakes,
//               A fires, B/X/Y call `button`, LB/RB call `cycle`
Item {
    id: pilot
    visible: false

    // -1..1, y up.
    property real steerX: 0
    property real steerY: 0
    // Degrees, accumulated by the right stick and drifting back to 0.
    property real orbitX: 0
    property real orbitY: 0
    // -1 (brake) .. 1 (boost).
    property real boost: 0
    // How much a person is in control, 0..1.
    property real manual: 0
    // Seconds between the autopilot's own shots; 0 for none.
    property real autoFire: 9
    // Seconds of rest before the autopilot takes over.
    property real patience: 5

    signal fire(real x, real y)
    signal cycle(int step)
    signal button(string name)

    property real _quiet: 100
    property real _wheel: 0
    property real _sinceWheel: 100
    property real _sinceFire: 0
    property real _phase: 0

    function shoot(x, y) {
        _sinceFire = 0;
        fire(x, y);
    }

    Connections {
        target: ambient.pointer
        function onPressed(x, y, button) {
            pilot._quiet = 0;
            if (button === Qt.LeftButton) pilot.shoot(x, y);
            else pilot.cycle(1);
        }
        function onWheel(steps) {
            pilot._sinceWheel = 0;
            pilot._wheel = Math.max(-1, Math.min(1, pilot._wheel + steps * 0.35));
        }
    }

    Connections {
        target: ambient.gamepad
        function onPressed(button) {
            pilot._quiet = 0;
            if (button === "a") pilot.shoot(pilot.steerX, pilot.steerY);
            else if (button === "l1" || button === "left") pilot.cycle(-1);
            else if (button === "r1" || button === "right") pilot.cycle(1);
            // Pads whose triggers are buttons too say so; they only boost and brake.
            else if (button !== "l2" && button !== "r2") pilot.button(button);
        }
    }

    Connections {
        target: ambient
        function onTick(dt) {
            const pad = ambient.gamepad;
            const stick = Math.max(Math.abs(pad.leftX), Math.abs(pad.leftY),
                                   Math.abs(pad.rightX), Math.abs(pad.rightY),
                                   pad.leftTrigger, pad.rightTrigger);
            pilot._quiet = stick > 0 ? 0 : pilot._quiet + dt;
            pilot._phase += dt;
            pilot._sinceWheel += dt;
            // Turning the wheel does not move the pointer.
            const pointing = ambient.pointer.inside && Math.min(ambient.pointer.idleSeconds, pilot._sinceWheel) < pilot.patience;
            const flying = pilot._quiet < pilot.patience;

            // Two slow waves that never line up, so it does not look like a loop.
            const t = pilot._phase;
            let x = Math.sin(t * 0.31) * 0.6 + Math.sin(t * 0.73 + 1.3) * 0.25;
            let y = Math.sin(t * 0.23 + 0.7) * 0.45 + Math.sin(t * 0.61) * 0.2;
            if (flying && stick > 0) { x = pad.leftX; y = pad.leftY; }
            else if (pointing) { x = ambient.pointer.x; y = ambient.pointer.y; }
            else if (flying) { x = 0; y = 0; }

            const held = flying || pointing;
            const k = 1 - Math.exp(-dt * (held ? 7 : 1.6));
            pilot.steerX += (x - pilot.steerX) * k;
            pilot.steerY += (y - pilot.steerY) * k;
            pilot.manual += ((held ? 1 : 0) - pilot.manual) * (1 - Math.exp(-dt * 3));

            const home = pad.rightX === 0 && pad.rightY === 0 ? Math.exp(-dt * 0.5) : 1;
            pilot.orbitX = (pilot.orbitX + pad.rightX * dt * 110) * home;
            pilot.orbitY = Math.max(-50, Math.min(50, (pilot.orbitY + pad.rightY * dt * 80) * home));

            pilot._wheel *= Math.exp(-dt * 0.9);
            const push = Math.max(-1, Math.min(1, pad.rightTrigger - pad.leftTrigger + pilot._wheel));
            pilot.boost += (push - pilot.boost) * (1 - Math.exp(-dt * 5));

            pilot._sinceFire += dt;
            if (pilot.autoFire > 0 && !held && pilot._sinceFire > pilot.autoFire) {
                pilot.shoot(Math.sin(t * 5.1) * 0.7, Math.sin(t * 3.7) * 0.5);
            }
        }
    }
}
