package com.vexora.home;

import android.view.MotionEvent;
import android.view.View;

/** Small shared view helpers. */
final class Ui {
    private Ui() {
    }

    /** Scale-down press feedback; returns false so the view keeps click/ripple handling. */
    static void pressScale(final View view) {
        view.setOnTouchListener(new View.OnTouchListener() {
            @Override
            public boolean onTouch(View v, MotionEvent ev) {
                switch (ev.getActionMasked()) {
                    case MotionEvent.ACTION_DOWN:
                        v.animate().cancel();
                        v.animate().scaleX(0.93f).scaleY(0.93f).setDuration(80).start();
                        break;
                    case MotionEvent.ACTION_UP:
                    case MotionEvent.ACTION_CANCEL:
                        v.animate().cancel();
                        v.animate().scaleX(1f).scaleY(1f).setDuration(140).start();
                        break;
                    default:
                        break;
                }
                return false;
            }
        });
    }
}
