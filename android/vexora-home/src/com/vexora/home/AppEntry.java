package com.vexora.home;

import android.content.ComponentName;
import android.graphics.drawable.Drawable;

/** One launchable activity resolved from PackageManager. */
final class AppEntry {
    final String label;
    final String packageName;
    final ComponentName component;
    final Drawable icon;
    final boolean game;
    final boolean system;

    AppEntry(String label, String packageName, ComponentName component, Drawable icon, boolean game, boolean system) {
        this.label = label;
        this.packageName = packageName;
        this.component = component;
        this.icon = icon;
        this.game = game;
        this.system = system;
    }
}
