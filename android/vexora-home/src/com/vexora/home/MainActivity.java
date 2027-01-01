package com.vexora.home;

import android.app.Activity;
import android.app.Dialog;
import android.app.WallpaperManager;
import android.content.ActivityNotFoundException;
import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.pm.ActivityInfo;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Typeface;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.Uri;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.view.animation.AccelerateInterpolator;
import android.view.animation.DecelerateInterpolator;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.GridView;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.Comparator;
import java.util.Date;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/**
 * VEXORA Home launcher.
 * Real data only: every tile, dock slot, game entry and search result comes from PackageManager.
 */
public class MainActivity extends Activity {

    private static final String TAG = "VexoraHome";
    private static final String PREFS = "vexora_home";
    private static final String KEY_WALLPAPER_SET = "wallpaper_set";

    private static final int TAB_HOME = 0;
    private static final int TAB_APPS = 1;
    private static final int TAB_GAMES = 2;

    private static final int COL_WHITE = 0xFFFFFFFF;
    private static final int COL_TITLE = 0xFFF2F5FA;
    private static final int COL_DIM = 0xFF9AA3B2;
    private static final int COL_MUTED = 0xFF8A93A3;
    private static final int COL_RED = 0xFFFF2D3F;
    private static final int COL_BLUE = 0xFF3B9EFF;
    private static final int COL_STROKE = 0xFF2A3140;

    private static final int MATCH_PARENT = ViewGroup.LayoutParams.MATCH_PARENT;
    private static final int WRAP_CONTENT = ViewGroup.LayoutParams.WRAP_CONTENT;

    private static final Typeface REGULAR = Typeface.create("sans-serif", Typeface.NORMAL);
    private static final Typeface MEDIUM = Typeface.create("sans-serif-medium", Typeface.NORMAL);

    private static final List<String> DOCK_PREFERRED = Arrays.asList(
            "com.android.settings",
            "com.android.dialer",
            "com.android.contacts",
            "com.android.messaging",
            "com.android.browser",
            "com.android.browser2",
            "com.android.chrome",
            "com.android.camera2",
            "com.android.deskclock",
            "com.android.gallery3d",
            "com.android.calendar",
            "com.android.calculator2",
            "com.android.email");

    private static final Set<String> KNOWN_GAME_PACKAGES = new HashSet<String>(Arrays.asList(
            "com.mojang.minecraftpe",
            "com.roblox.client",
            "com.epicgames.fortnite",
            "com.supercell.clashofclans",
            "com.supercell.clashroyale",
            "com.supercell.brawlstars",
            "com.innersloth.spacemafia",
            "com.rockstargames.gtasa",
            "com.ea.game.pvz2_row",
            "com.gameloft.android.ANMP.GloftA9HM",
            "com.king.candycrushsaga",
            "com.dreamgames.royalmatch",
            "com.tencent.ig",
            "com.pubg.krmobile",
            "com.activision.callofduty.shooter",
            "com.ea.gp.fifamobile",
            "com.nianticlabs.pokemongo",
            "com.rovio.baba",
            "com.outfit7.mytalkingtomfree"));

    private float density;
    private SharedPreferences prefs;

    // data
    private List<AppEntry> allEntries = new ArrayList<AppEntry>();
    private List<AppEntry> games = new ArrayList<AppEntry>();

    // chrome
    private TextView statusChip;
    private TextView headerClock;
    private TextView headerDate;
    private EditText searchEdit;
    private TextView[] tabPills = new TextView[3];
    private TextView tabSummary;

    // pages
    private View homePage;
    private View appsPage;
    private View gamesPage;
    private LinearLayout heroClockBox;
    private TextView heroClock;
    private TextView heroDate;
    private LinearLayout gameCard;
    private TextView gamesSummary;
    private GridView homeGrid;
    private GridView appsGrid;
    private GridView gamesGrid;
    private TextView homeEmpty;
    private TextView appsEmpty;
    private TextView gamesEmptySearch;
    private LinearLayout gamesEmptyCard;
    private LinearLayout dockRow;

    // adapters
    private AppAdapter homeAdapter;
    private AppAdapter appsAdapter;
    private AppAdapter gamesAdapter;

    private int currentTab = TAB_HOME;

    // clock / battery
    private Handler clockHandler;
    private Runnable clockRunnable;
    private SimpleDateFormat timeFmt;
    private SimpleDateFormat shortDateFmt;
    private SimpleDateFormat longDateFmt;
    private BatteryManager batteryManager;

    // live status: battery + network
    private int batteryLevel = -1;
    private int batteryScale = 100;
    private boolean batteryCharging;
    private String networkLabel = "OFFLINE";
    private ConnectivityManager connectivityManager;
    private ConnectivityManager.NetworkCallback networkCallback;
    private boolean netCallbackRegistered;
    private BroadcastReceiver batteryReceiver;
    private boolean batteryReceiverRegistered;

    // package listener
    private BroadcastReceiver packageReceiver;
    private boolean receiverRegistered;

    private final AppAdapter.Listener entryListener = new AppAdapter.Listener() {
        @Override
        public void onEntryClick(AppEntry entry, View cell) {
            launchEntry(entry);
        }

        @Override
        public void onEntryLongClick(AppEntry entry, View cell) {
            showAppMenu(entry);
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        // True fullscreen from the first frame: no title bar, no status bar, and the
        // immersive-sticky hide state applied again on every focus gain so an incoming
        // notification banner can never leave the system clock sitting on the VEXORA HOME
        // header. Status bar text (1:58) colliding with the header was the reported bug.
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        getWindow().setFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN,
                WindowManager.LayoutParams.FLAG_FULLSCREEN);
                density = getResources().getDisplayMetrics().density;
        prefs = getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        batteryManager = (BatteryManager) getSystemService(Context.BATTERY_SERVICE);
        connectivityManager = (ConnectivityManager) getSystemService(Context.CONNECTIVITY_SERVICE);
        timeFmt = new SimpleDateFormat("HH:mm", Locale.getDefault());
        shortDateFmt = new SimpleDateFormat("EEE, d MMM", Locale.getDefault());
        longDateFmt = new SimpleDateFormat("EEEE, d MMMM", Locale.getDefault());

        applyImmersive();
        getWindow().setBackgroundDrawableResource(R.drawable.vexora_wallpaper);
        setContentView(buildRoot());

        clockHandler = new Handler(Looper.getMainLooper());
        clockRunnable = new Runnable() {
            @Override
            public void run() {
                updateClock();
                long delay = 60000L - (System.currentTimeMillis() % 60000L) + 100L;
                if (clockHandler != null) {
                    clockHandler.postDelayed(this, delay);
                }
            }
        };

        packageReceiver = new BroadcastReceiver() {
            @Override
            public void onReceive(Context context, Intent intent) {
                refreshApps(false);
            }
        };

        batteryReceiver = new BroadcastReceiver() {
            @Override
            public void onReceive(Context context, Intent intent) {
                handleBatteryIntent(intent);
            }
        };

        // ConnectivityManager delivers callbacks on its own handler thread; hop to the UI thread
        // before touching the status chip TextView.
        networkCallback = new ConnectivityManager.NetworkCallback() {
            @Override
            public void onAvailable(Network network) {
                postNetworkRefresh();
            }

            @Override
            public void onLost(Network network) {
                postNetworkRefresh();
            }

            @Override
            public void onCapabilitiesChanged(Network network, NetworkCapabilities caps) {
                postNetworkRefresh();
            }
        };

        installWallpaperOnce();
        updateClock();
    }

    private void applyImmersive() {
        getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            applyImmersive();
        }
    }

    private void installWallpaperOnce() {
        if (prefs.getBoolean(KEY_WALLPAPER_SET, false)) {
            return;
        }
        try {
            WallpaperManager wm = WallpaperManager.getInstance(this);
            Bitmap bmp = BitmapFactory.decodeResource(getResources(), R.drawable.vexora_wallpaper);
            if (bmp != null) {
                wm.setBitmap(bmp, null, true, WallpaperManager.FLAG_SYSTEM);
                bmp.recycle();
                prefs.edit().putBoolean(KEY_WALLPAPER_SET, true).apply();
                Log.i(TAG, "system wallpaper set to VEXORA wallpaper");
            }
        } catch (Throwable t) {
            Log.w(TAG, "wallpaper apply failed", t);
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        registerPackageListener();
        registerStatusListeners();
        refreshApps(allEntries.isEmpty());
        clockHandler.removeCallbacks(clockRunnable);
        clockRunnable.run();
        applyImmersive();
    }

    @Override
    protected void onPause() {
        super.onPause();
        if (clockHandler != null && clockRunnable != null) {
            clockHandler.removeCallbacks(clockRunnable);
        }
        if (receiverRegistered && packageReceiver != null) {
            try {
                unregisterReceiver(packageReceiver);
            } catch (IllegalArgumentException ignored) {
            }
            receiverRegistered = false;
        }
        unregisterStatusListeners();
        if (searchEdit != null) {
            hideKeyboard();
        }
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        if (clockHandler != null) {
            clockHandler.removeCallbacks(clockRunnable);
            clockHandler = null;
        }
    }

    private void registerPackageListener() {
        if (receiverRegistered) {
            return;
        }
        IntentFilter filter = new IntentFilter();
        filter.addAction(Intent.ACTION_PACKAGE_ADDED);
        filter.addAction(Intent.ACTION_PACKAGE_REMOVED);
        filter.addAction(Intent.ACTION_PACKAGE_REPLACED);
        filter.addAction(Intent.ACTION_PACKAGE_CHANGED);
        filter.addDataScheme("package");
        registerReceiver(packageReceiver, filter);
        receiverRegistered = true;
    }

    @Override
    public void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        if (currentTab != TAB_HOME) {
            setTab(TAB_HOME);
        } else if (homeGrid != null) {
            homeGrid.setSelection(0);
        }
        if (searchEdit != null && searchEdit.getText().length() > 0) {
            searchEdit.setText("");
        }
    }

    @Override
    public void onBackPressed() {
        if (currentTab != TAB_HOME) {
            setTab(TAB_HOME);
        }
        // On Home: intentionally do nothing.
    }

    // ------------------------------------------------------------------ layout

    private int dp(float value) {
        return Math.round(value * density);
    }

    private TextView label(String text, float sizeSp, int color, boolean medium) {
        TextView tv = new TextView(this);
        tv.setText(text);
        tv.setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeSp);
        tv.setTextColor(color);
        tv.setTypeface(medium ? MEDIUM : REGULAR);
        tv.setIncludeFontPadding(false);
        return tv;
    }

    private View buildRoot() {
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundResource(R.drawable.vexora_wallpaper);

        View scrim = new View(this);
        scrim.setBackgroundResource(R.drawable.scrim);
        root.addView(scrim, new FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT));

        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        root.addView(column, new FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT));

        column.addView(buildHeader(), new LinearLayout.LayoutParams(MATCH_PARENT, dp(36)));
        column.addView(buildSearchRow(), new LinearLayout.LayoutParams(MATCH_PARENT, dp(40)));
        column.addView(buildTabsRow(), new LinearLayout.LayoutParams(MATCH_PARENT, dp(32)));

        FrameLayout content = new FrameLayout(this);
        column.addView(content, new LinearLayout.LayoutParams(MATCH_PARENT, 0, 1f));

        homePage = buildHomePage();
        appsPage = buildAppsPage();
        gamesPage = buildGamesPage();
        content.addView(homePage, new FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT));
        content.addView(appsPage, new FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT));
        content.addView(gamesPage, new FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT));
        appsPage.setVisibility(View.GONE);
        gamesPage.setVisibility(View.GONE);

        dockRow = new LinearLayout(this);
        dockRow.setOrientation(LinearLayout.HORIZONTAL);
        dockRow.setGravity(Gravity.CENTER_VERTICAL);
        dockRow.setBackgroundResource(R.drawable.dock_bg);
        dockRow.setPadding(dp(6), dp(4), dp(6), dp(4));
        LinearLayout.LayoutParams dockLp = new LinearLayout.LayoutParams(MATCH_PARENT, dp(56));
        dockLp.setMargins(dp(14), dp(2), dp(14), dp(8));
        column.addView(dockRow, dockLp);

        return root;
    }

    private View buildHeader() {
        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setPadding(dp(14), 0, dp(14), 0);

        ImageView logo = new ImageView(this);
        logo.setImageResource(R.drawable.vexora_logo);
        logo.setScaleType(ImageView.ScaleType.FIT_CENTER);
        header.addView(logo, new LinearLayout.LayoutParams(dp(19), dp(19)));

        TextView w1 = label("VEXORA", 13f, COL_WHITE, true);
        w1.setLetterSpacing(0.16f);
        LinearLayout.LayoutParams wlp = new LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT);
        wlp.leftMargin = dp(6);
        header.addView(w1, wlp);

        TextView w2 = label("HOME", 13f, COL_RED, true);
        w2.setLetterSpacing(0.16f);
        LinearLayout.LayoutParams w2lp = new LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT);
        w2lp.leftMargin = dp(5);
        header.addView(w2, w2lp);

        View spacer = new View(this);
        header.addView(spacer, new LinearLayout.LayoutParams(0, 1, 1f));

        statusChip = label("", 8.5f, 0xFFC7CEDB, true);
        statusChip.setLetterSpacing(0.06f);
        statusChip.setBackgroundResource(R.drawable.chip_bg);
        statusChip.setPadding(dp(8), dp(3), dp(8), dp(3));
        LinearLayout.LayoutParams chipLp = new LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT);
        chipLp.rightMargin = dp(10);
        header.addView(statusChip, chipLp);

        LinearLayout timeCol = new LinearLayout(this);
        timeCol.setOrientation(LinearLayout.VERTICAL);
        timeCol.setGravity(Gravity.END);
        headerClock = label("--:--", 13.5f, COL_WHITE, true);
        headerClock.setGravity(Gravity.END);
        headerDate = label("", 8.5f, COL_DIM, false);
        headerDate.setGravity(Gravity.END);
        headerDate.setLetterSpacing(0.04f);
        timeCol.addView(headerClock);
        timeCol.addView(headerDate);
        header.addView(timeCol);
        return header;
    }

    private View buildSearchRow() {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(14), dp(3), dp(14), dp(3));

        searchEdit = new EditText(this);
        searchEdit.setSingleLine(true);
        searchEdit.setHint("Search apps");
        searchEdit.setHintTextColor(0xFF7C8596);
        searchEdit.setTextColor(COL_WHITE);
        searchEdit.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        searchEdit.setTypeface(REGULAR);
        searchEdit.setIncludeFontPadding(false);
        searchEdit.setGravity(Gravity.CENTER_VERTICAL);
        searchEdit.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        // NO_EXTRACT_UI keeps the AOSP keyboard as a strip in landscape instead of replacing the whole launcher.
        searchEdit.setImeOptions(EditorInfo.IME_ACTION_DONE | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        searchEdit.setBackgroundResource(R.drawable.search_bg);
        searchEdit.setPadding(dp(13), 0, dp(12), 0);
        searchEdit.setCompoundDrawablesWithIntrinsicBounds(R.drawable.ic_search, 0, 0, 0);
        searchEdit.setCompoundDrawablePadding(dp(8));
        searchEdit.addTextChangedListener(new TextWatcher() {
            @Override
            public void beforeTextChanged(CharSequence s, int start, int count, int after) {
            }

            @Override
            public void onTextChanged(CharSequence s, int start, int before, int count) {
            }

            @Override
            public void afterTextChanged(Editable s) {
                applyFilter(s == null ? "" : s.toString(), false);
            }
        });
        searchEdit.setOnEditorActionListener(new TextView.OnEditorActionListener() {
            @Override
            public boolean onEditorAction(TextView v, int actionId, KeyEvent event) {
                if (actionId == EditorInfo.IME_ACTION_DONE || actionId == EditorInfo.IME_ACTION_SEARCH) {
                    hideKeyboard();
                    searchEdit.clearFocus();
                    return true;
                }
                return false;
            }
        });
        row.addView(searchEdit, new LinearLayout.LayoutParams(MATCH_PARENT, dp(34)));
        return row;
    }

    private View buildTabsRow() {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(14), 0, dp(14), 0);

        String[] names = {"Home", "Apps", "Games"};
        for (int i = 0; i < 3; i++) {
            final int idx = i;
            TextView tv = label(names[i], 11f, 0xFFC7CEDB, true);
            tv.setGravity(Gravity.CENTER);
            tv.setPadding(dp(16), 0, dp(16), 0);
            tv.setBackgroundResource(R.drawable.pill_unselected);
            tv.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    setTab(idx);
                }
            });
            Ui.pressScale(tv);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(WRAP_CONTENT, dp(27));
            lp.rightMargin = dp(6);
            row.addView(tv, lp);
            tabPills[i] = tv;
        }

        View spacer = new View(this);
        row.addView(spacer, new LinearLayout.LayoutParams(0, 1, 1f));

        tabSummary = label("", 9f, COL_MUTED, true);
        tabSummary.setLetterSpacing(0.1f);
        tabSummary.setGravity(Gravity.END);
        row.addView(tabSummary);
        updateTabPills();
        return row;
    }

    private View buildSectionRow(String title, String trailing, boolean clickable, View.OnClickListener listener) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(MATCH_PARENT, dp(18));
        lp.topMargin = dp(4);
        row.setLayoutParams(lp);

        TextView t = label(title, 8.5f, COL_MUTED, true);
        t.setLetterSpacing(0.16f);
        row.addView(t);

        View spacer = new View(this);
        row.addView(spacer, new LinearLayout.LayoutParams(0, 1, 1f));

        if (trailing != null) {
            TextView a = label(trailing, 8.5f, clickable ? COL_RED : COL_MUTED, true);
            a.setLetterSpacing(0.1f);
            if (clickable) {
                a.setPadding(dp(10), dp(4), dp(2), dp(4));
                a.setOnClickListener(listener);
                Ui.pressScale(a);
            }
            row.addView(a);
        }
        return row;
    }

    private View buildHomePage() {
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(14), dp(4), dp(14), 0);

        LinearLayout heroRow = new LinearLayout(this);
        heroRow.setOrientation(LinearLayout.HORIZONTAL);

        LinearLayout heroCard = new LinearLayout(this);
        heroCard.setOrientation(LinearLayout.HORIZONTAL);
        heroCard.setGravity(Gravity.CENTER_VERTICAL);
        heroCard.setBackgroundResource(R.drawable.card_bg);
        heroCard.setPadding(dp(12), 0, dp(12), 0);

        heroClockBox = new LinearLayout(this);
        heroClockBox.setOrientation(LinearLayout.VERTICAL);
        heroClock = label("--:--", 20f, COL_WHITE, true);
        heroDate = label("", 9.5f, COL_DIM, false);
        heroClockBox.addView(heroClock);
        heroClockBox.addView(heroDate);
        heroCard.addView(heroClockBox);

        View sp = new View(this);
        heroCard.addView(sp, new LinearLayout.LayoutParams(0, 1, 1f));

        TextView badge = label("VEXORA", 8f, COL_RED, true);
        badge.setLetterSpacing(0.16f);
        GradientDrawable badgeBg = new GradientDrawable();
        badgeBg.setShape(GradientDrawable.RECTANGLE);
        badgeBg.setCornerRadius(dp(11));
        badgeBg.setColor(0x1AFF2D3F);
        badgeBg.setStroke(dp(1), COL_RED);
        badge.setBackground(badgeBg);
        badge.setPadding(dp(9), dp(4), dp(9), dp(4));
        heroCard.addView(badge);
        heroRow.addView(heroCard, new LinearLayout.LayoutParams(0, MATCH_PARENT, 1.42f));

        View gap = new View(this);
        heroRow.addView(gap, new LinearLayout.LayoutParams(dp(8), 1));

        gameCard = new LinearLayout(this);
        gameCard.setOrientation(LinearLayout.VERTICAL);
        gameCard.setGravity(Gravity.CENTER_VERTICAL);
        gameCard.setBackgroundResource(R.drawable.card_accent_bg);
        gameCard.setPadding(dp(12), 0, dp(12), 0);
        gameCard.setClickable(true);
        gameCard.setForeground(getDrawable(R.drawable.dock_ripple));

        LinearLayout gcTop = new LinearLayout(this);
        gcTop.setOrientation(LinearLayout.HORIZONTAL);
        gcTop.setGravity(Gravity.CENTER_VERTICAL);
        TextView gcTitle = label("GAME LIBRARY", 8.5f, COL_WHITE, true);
        gcTitle.setLetterSpacing(0.14f);
        gcTop.addView(gcTitle);
        View gcSp = new View(this);
        gcTop.addView(gcSp, new LinearLayout.LayoutParams(0, 1, 1f));
        TextView gcArrow = label("OPEN >", 8f, COL_RED, true);
        gcArrow.setLetterSpacing(0.1f);
        gcTop.addView(gcArrow);
        gameCard.addView(gcTop);

        gamesSummary = label("", 9.5f, COL_DIM, false);
        LinearLayout.LayoutParams sumLp = new LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT);
        sumLp.topMargin = dp(2);
        gameCard.addView(gamesSummary, sumLp);
        gameCard.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                setTab(TAB_GAMES);
            }
        });
        Ui.pressScale(gameCard);
        heroRow.addView(gameCard, new LinearLayout.LayoutParams(0, MATCH_PARENT, 1f));

        page.addView(heroRow, new LinearLayout.LayoutParams(MATCH_PARENT, dp(52)));

        page.addView(buildSectionRow("INSTALLED APPS", "ALL APPS >", true, new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                setTab(TAB_APPS);
            }
        }));

        FrameLayout gridHolder = new FrameLayout(this);
        homeAdapter = new AppAdapter(this, entryListener);
        homeGrid = createGrid(homeAdapter, 5);
        gridHolder.addView(homeGrid, new FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT));
        homeEmpty = label("", 11f, COL_DIM, false);
        homeEmpty.setGravity(Gravity.CENTER);
        homeEmpty.setVisibility(View.GONE);
        gridHolder.addView(homeEmpty, new FrameLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT, Gravity.CENTER));
        page.addView(gridHolder, new LinearLayout.LayoutParams(MATCH_PARENT, 0, 1f));
        return page;
    }

    private View buildAppsPage() {
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(14), dp(4), dp(14), 0);
        page.addView(buildSectionRow("ALL APPS", "SORTED A - Z", false, null));

        FrameLayout gridHolder = new FrameLayout(this);
        appsAdapter = new AppAdapter(this, entryListener);
        appsGrid = createGrid(appsAdapter, 6);
        gridHolder.addView(appsGrid, new FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT));
        appsEmpty = label("", 11f, COL_DIM, false);
        appsEmpty.setGravity(Gravity.CENTER);
        appsEmpty.setVisibility(View.GONE);
        gridHolder.addView(appsEmpty, new FrameLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT, Gravity.CENTER));
        page.addView(gridHolder, new LinearLayout.LayoutParams(MATCH_PARENT, 0, 1f));
        return page;
    }

    private View buildGamesPage() {
        FrameLayout page = new FrameLayout(this);

        gamesAdapter = new AppAdapter(this, entryListener);
        gamesGrid = createGrid(gamesAdapter, 6);
        FrameLayout.LayoutParams glp = new FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT);
        glp.setMargins(dp(10), dp(2), dp(10), 0);
        page.addView(gamesGrid, glp);

        gamesEmptyCard = new LinearLayout(this);
        gamesEmptyCard.setOrientation(LinearLayout.VERTICAL);
        gamesEmptyCard.setGravity(Gravity.CENTER_HORIZONTAL);
        gamesEmptyCard.setBackgroundResource(R.drawable.card_bg);
        gamesEmptyCard.setPadding(dp(24), dp(12), dp(24), dp(12));

        FrameLayout iconHolder = new FrameLayout(this);
        iconHolder.setBackgroundResource(R.drawable.icon_circle_bg);
        ImageView gIcon = new ImageView(this);
        gIcon.setImageResource(R.drawable.ic_gamepad);
        iconHolder.addView(gIcon, new FrameLayout.LayoutParams(dp(26), dp(26), Gravity.CENTER));
        gamesEmptyCard.addView(iconHolder, new LinearLayout.LayoutParams(dp(44), dp(44)));

        TextView t1 = label("GAME LIBRARY", 8.5f, COL_RED, true);
        t1.setLetterSpacing(0.18f);
        LinearLayout.LayoutParams t1lp = new LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT);
        t1lp.topMargin = dp(7);
        gamesEmptyCard.addView(t1, t1lp);

        TextView t2 = label("No games installed yet", 14f, COL_WHITE, true);
        LinearLayout.LayoutParams t2lp = new LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT);
        t2lp.topMargin = dp(3);
        gamesEmptyCard.addView(t2, t2lp);

        TextView t3 = label("Install a game and it appears here automatically.", 10f, COL_DIM, false);
        t3.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams t3lp = new LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT);
        t3lp.topMargin = dp(3);
        gamesEmptyCard.addView(t3, t3lp);

        TextView t4 = label("adb install game.apk", 9.5f, COL_BLUE, true);
        t4.setTypeface(Typeface.MONOSPACE);
        t4.setBackgroundResource(R.drawable.chip_bg);
        t4.setPadding(dp(10), dp(4), dp(10), dp(4));
        LinearLayout.LayoutParams t4lp = new LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT);
        t4lp.topMargin = dp(8);
        gamesEmptyCard.addView(t4, t4lp);

        FrameLayout.LayoutParams clp = new FrameLayout.LayoutParams(dp(430), WRAP_CONTENT, Gravity.CENTER);
        page.addView(gamesEmptyCard, clp);

        gamesEmptySearch = label("", 11f, COL_DIM, false);
        gamesEmptySearch.setGravity(Gravity.CENTER);
        gamesEmptySearch.setVisibility(View.GONE);
        page.addView(gamesEmptySearch, new FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.CENTER));
        return page;
    }

    private GridView createGrid(AppAdapter adapter, int columns) {
        GridView grid = new GridView(this);
        grid.setNumColumns(columns);
        grid.setStretchMode(GridView.STRETCH_COLUMN_WIDTH);
        grid.setColumnWidth(dp(48));
        grid.setAdapter(adapter);
        grid.setSelector(new ColorDrawable(0x00000000));
        grid.setDrawSelectorOnTop(false);
        grid.setVerticalSpacing(0);
        grid.setHorizontalSpacing(0);
        grid.setClipToPadding(false);
        grid.setPadding(0, dp(2), 0, dp(2));
        grid.setVerticalScrollBarEnabled(false);
        grid.setOverScrollMode(View.OVER_SCROLL_NEVER);
        grid.setFocusable(false);
        grid.setFocusableInTouchMode(false);
        return grid;
    }

    // ------------------------------------------------------------------ data

    private List<AppEntry> loadApps() {
        PackageManager pm = getPackageManager();
        Intent intent = new Intent(Intent.ACTION_MAIN, null);
        intent.addCategory(Intent.CATEGORY_LAUNCHER);
        List<ResolveInfo> resolved;
        try {
            resolved = pm.queryIntentActivities(intent, 0);
        } catch (Throwable t) {
            Log.w(TAG, "queryIntentActivities failed", t);
            resolved = new ArrayList<ResolveInfo>();
        }
        String self = getPackageName();
        List<AppEntry> out = new ArrayList<AppEntry>(resolved.size());
        Drawable fallbackIcon = pm.getDefaultActivityIcon();
        for (ResolveInfo ri : resolved) {
            ActivityInfo ai = ri.activityInfo;
            if (ai == null || ai.packageName == null || ai.name == null) {
                continue;
            }
            if (self.equals(ai.packageName)) {
                continue;
            }
            CharSequence cs = ri.loadLabel(pm);
            String label = cs == null ? null : cs.toString().trim();
            if (label == null || label.length() == 0) {
                label = ai.packageName;
            }
            Drawable icon;
            try {
                icon = ri.loadIcon(pm);
            } catch (Throwable t) {
                icon = null;
            }
            if (icon == null) {
                icon = fallbackIcon;
            }
            ApplicationInfo app = ai.applicationInfo;
            boolean system = app != null && (app.flags & ApplicationInfo.FLAG_SYSTEM) != 0;
            boolean game = isGame(app, ai.packageName);
            ComponentName cn = new ComponentName(ai.packageName, ai.name);
            out.add(new AppEntry(label, ai.packageName, cn, icon, game, system));
        }
        Collections.sort(out, new Comparator<AppEntry>() {
            @Override
            public int compare(AppEntry a, AppEntry b) {
                int c = a.label.compareToIgnoreCase(b.label);
                if (c != 0) {
                    return c;
                }
                return a.packageName.compareToIgnoreCase(b.packageName);
            }
        });
        return out;
    }

    private boolean isGame(ApplicationInfo app, String pkg) {
        if (KNOWN_GAME_PACKAGES.contains(pkg)) {
            return true;
        }
        if (app == null) {
            return false;
        }
        if (app.category == ApplicationInfo.CATEGORY_GAME) {
            return true;
        }
        return false;
    }

    private void refreshApps(boolean animate) {
        if (homeAdapter == null) {
            return;
        }
        allEntries = loadApps();
        games = new ArrayList<AppEntry>();
        for (AppEntry e : allEntries) {
            // User-installed APKs (sideloaded via adb) have no CATEGORY_GAME in their
            // manifest, so they would never show in the GAME LIBRARY grid. Treat any
            // non-system app other than VEXORA Home itself as a game entry.
            if (e.game || (!e.system && !getPackageName().equals(e.packageName))) {
                games.add(e);
            }
        }
        rebuildDock();
        String q = searchEdit.getText() == null ? "" : searchEdit.getText().toString();
        applyFilter(q, animate);
        updateSummaries();
        if (!animate && currentTab == TAB_GAMES && !games.isEmpty()) {
            gamesAdapter.replayEntrance();
        }
    }

    private List<AppEntry> filterList(List<AppEntry> source, String needle) {
        List<AppEntry> out = new ArrayList<AppEntry>();
        if (source == null) {
            return out;
        }
        if (needle.isEmpty()) {
            out.addAll(source);
            return out;
        }
        for (AppEntry e : source) {
            if (e.label.toLowerCase(Locale.ROOT).contains(needle)
                    || e.packageName.toLowerCase(Locale.ROOT).contains(needle)) {
                out.add(e);
            }
        }
        return out;
    }

    private void applyFilter(String query, boolean animate) {
        if (homeAdapter == null) {
            return;
        }
        String raw = query == null ? "" : query.trim();
        String needle = raw.toLowerCase(Locale.ROOT);
        List<AppEntry> fAll = filterList(allEntries, needle);
        List<AppEntry> fGames = filterList(games, needle);
        homeAdapter.setItems(fAll, animate);
        appsAdapter.setItems(fAll, false);
        gamesAdapter.setItems(fGames, false);

        if (fAll.isEmpty()) {
            String msg = needle.isEmpty() ? "No launchable apps found" : "No apps match \"" + raw + "\"";
            homeEmpty.setText(msg);
            homeEmpty.setVisibility(View.VISIBLE);
            appsEmpty.setText(msg);
            appsEmpty.setVisibility(View.VISIBLE);
        } else {
            homeEmpty.setVisibility(View.GONE);
            appsEmpty.setVisibility(View.GONE);
        }

        boolean hasGames = !games.isEmpty();
        gamesGrid.setVisibility(hasGames ? View.VISIBLE : View.GONE);
        gamesEmptyCard.setVisibility(hasGames ? View.GONE : View.VISIBLE);
        if (hasGames && fGames.isEmpty()) {
            gamesEmptySearch.setText("No games match \"" + raw + "\"");
            gamesEmptySearch.setVisibility(View.VISIBLE);
        } else {
            gamesEmptySearch.setVisibility(View.GONE);
        }
    }

    private void updateSummaries() {
        int nApps = allEntries.size();
        int nGames = games.size();
        tabSummary.setText(nApps + " APPS  /  " + nGames + " GAMES");
        if (nGames == 0) {
            gamesSummary.setText("No games installed - tap to open");
        } else {
            gamesSummary.setText(nGames + (nGames == 1 ? " game ready - tap to open" : " games ready - tap to open"));
        }
    }

    private void rebuildDock() {
        dockRow.removeAllViews();
        List<AppEntry> picks = new ArrayList<AppEntry>();
        Set<String> used = new HashSet<String>();
        for (String pkg : DOCK_PREFERRED) {
            if (picks.size() >= 5) {
                break;
            }
            if (used.contains(pkg)) {
                continue;
            }
            for (AppEntry e : allEntries) {
                if (e.packageName.equals(pkg)) {
                    picks.add(e);
                    used.add(pkg);
                    break;
                }
            }
        }
        for (AppEntry e : allEntries) {
            if (picks.size() >= 5) {
                break;
            }
            if (used.add(e.packageName)) {
                picks.add(e);
            }
        }
        if (picks.size() > 5) {
            picks = picks.subList(0, 5);
        }
        if (picks.isEmpty()) {
            dockRow.setVisibility(View.GONE);
            return;
        }
        dockRow.setVisibility(View.VISIBLE);
        for (final AppEntry e : picks) {
            LinearLayout item = new LinearLayout(this);
            item.setOrientation(LinearLayout.VERTICAL);
            item.setGravity(Gravity.CENTER_HORIZONTAL | Gravity.CENTER_VERTICAL);
            item.setClickable(true);
            item.setBackgroundResource(R.drawable.dock_ripple);
            item.setPadding(dp(2), dp(2), dp(2), dp(2));

            ImageView iv = new ImageView(this);
            iv.setImageDrawable(e.icon);
            iv.setScaleType(ImageView.ScaleType.FIT_CENTER);
            item.addView(iv, new LinearLayout.LayoutParams(dp(30), dp(30)));

            TextView tv = label(e.label, 9f, 0xFFE8ECF3, false);
            tv.setGravity(Gravity.CENTER);
            tv.setSingleLine(true);
            tv.setEllipsize(android.text.TextUtils.TruncateAt.END);
            LinearLayout.LayoutParams tlp = new LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT);
            tlp.topMargin = dp(1);
            item.addView(tv, tlp);
            item.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    launchEntry(e);
                }
            });
            item.setOnLongClickListener(new View.OnLongClickListener() {
                @Override
                public boolean onLongClick(View v) {
                    showAppMenu(e);
                    return true;
                }
            });
            Ui.pressScale(item);
            dockRow.addView(item, new LinearLayout.LayoutParams(0, MATCH_PARENT, 1f));
        }
    }

    // ------------------------------------------------------------------ tabs

    private View pageAt(int index) {
        if (index == TAB_APPS) {
            return appsPage;
        }
        if (index == TAB_GAMES) {
            return gamesPage;
        }
        return homePage;
    }

    private void updateTabPills() {
        if (tabPills == null) {
            return;
        }
        for (int i = 0; i < tabPills.length; i++) {
            if (tabPills[i] == null) {
                continue;
            }
            boolean selected = (i == currentTab);
            tabPills[i].setBackgroundResource(selected ? R.drawable.pill_selected : R.drawable.pill_unselected);
            tabPills[i].setTextColor(selected ? COL_WHITE : 0xFFC7CEDB);
        }
    }

    private void setTab(int index) {
        if (pageAt(index) == null) {
            return;
        }
        if (index == currentTab) {
            if (index == TAB_HOME) {
                homeGrid.setSelection(0);
            } else if (index == TAB_APPS) {
                appsGrid.setSelection(0);
            } else if (index == TAB_GAMES && !games.isEmpty()) {
                gamesGrid.setSelection(0);
            }
            hideKeyboard();
            if (searchEdit != null) {
                searchEdit.clearFocus();
            }
            return;
        }
        int dir = index > currentTab ? 1 : -1;
        final View oldPage = pageAt(currentTab);
        final View newPage = pageAt(index);
        currentTab = index;
        updateTabPills();

        oldPage.animate().cancel();
        newPage.animate().cancel();
        for (int i = 0; i < 3; i++) {
            final View p = pageAt(i);
            if (p == newPage) {
                continue;
            }
            p.animate().cancel();
            if (p.getVisibility() == View.VISIBLE) {
                p.animate()
                        .alpha(0f)
                        .translationX(-dir * dp(26))
                        .setDuration(130)
                        .setInterpolator(new AccelerateInterpolator())
                        .withEndAction(new Runnable() {
                            @Override
                            public void run() {
                                if (pageAt(currentTab) != p) {
                                    p.setVisibility(View.GONE);
                                }
                                p.setAlpha(1f);
                                p.setTranslationX(0f);
                            }
                        })
                        .start();
            } else {
                p.setAlpha(1f);
                p.setTranslationX(0f);
            }
        }

        newPage.setVisibility(View.VISIBLE);
        newPage.setAlpha(0f);
        newPage.setTranslationX(dir * dp(26));
        newPage.animate()
                .alpha(1f)
                .translationX(0f)
                .setDuration(190)
                .setInterpolator(new DecelerateInterpolator(1.4f))
                .start();

        if (index == TAB_APPS) {
            appsAdapter.replayEntrance();
        } else if (index == TAB_GAMES) {
            if (!games.isEmpty()) {
                gamesAdapter.replayEntrance();
            }
        } else {
            homeAdapter.replayEntrance();
        }

        if (searchEdit != null) {
            searchEdit.clearFocus();
        }
        hideKeyboard();
    }

    // ------------------------------------------------------------------ clock

    private void updateClock() {
        Date now = new Date();
        String time = timeFmt.format(now);
        headerClock.setText(time);
        heroClock.setText(time);
        headerDate.setText(shortDateFmt.format(now));
        heroDate.setText(longDateFmt.format(now));
        String androidTag = "ANDROID " + Build.VERSION.RELEASE;
        statusChip.setText(buildStatusText(androidTag));
    }

    private void registerStatusListeners() {
        if (!batteryReceiverRegistered && batteryReceiver != null) {
            Intent sticky = registerReceiver(batteryReceiver, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
            batteryReceiverRegistered = true;
            if (sticky != null) {
                handleBatteryIntent(sticky);
            }
        }
        if (!netCallbackRegistered && connectivityManager != null && networkCallback != null) {
            try {
                connectivityManager.registerDefaultNetworkCallback(networkCallback);
                netCallbackRegistered = true;
            } catch (Throwable t) {
                Log.w(TAG, "network callback register failed", t);
            }
        }
        refreshNetworkLabel();
        updateStatusChip();
    }

    private void unregisterStatusListeners() {
        if (batteryReceiverRegistered && batteryReceiver != null) {
            try {
                unregisterReceiver(batteryReceiver);
            } catch (IllegalArgumentException ignored) {
            }
            batteryReceiverRegistered = false;
        }
        if (netCallbackRegistered && connectivityManager != null && networkCallback != null) {
            try {
                connectivityManager.unregisterNetworkCallback(networkCallback);
            } catch (IllegalArgumentException ignored) {
            }
            netCallbackRegistered = false;
        }
    }

    private void handleBatteryIntent(Intent intent) {
        if (intent == null) {
            return;
        }
        int level = intent.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
        int scale = intent.getIntExtra(BatteryManager.EXTRA_SCALE, 100);
        int status = intent.getIntExtra(BatteryManager.EXTRA_STATUS, -1);
        if (level >= 0 && scale > 0) {
            batteryLevel = Math.max(0, Math.min(100, Math.round(level * 100f / scale)));
            batteryScale = scale;
        }
        batteryCharging = status == BatteryManager.BATTERY_STATUS_CHARGING
                || status == BatteryManager.BATTERY_STATUS_FULL;
        updateStatusChip();
    }

    private void postNetworkRefresh() {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                refreshNetworkLabel();
            }
        });
    }

    private void refreshNetworkLabel() {
        String label = "OFFLINE";
        try {
            if (connectivityManager != null) {
                Network active = connectivityManager.getActiveNetwork();
                NetworkCapabilities caps = active == null ? null : connectivityManager.getNetworkCapabilities(active);
                if (caps != null && caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET)) {
                    if (caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)) {
                        label = "WIFI";
                    } else if (caps.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR)) {
                        label = "MOBILE";
                    } else if (caps.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET)) {
                        label = "ETHERNET";
                    } else {
                        label = "ONLINE";
                    }
                }
            }
        } catch (Throwable t) {
            Log.w(TAG, "network label failed", t);
        }
        networkLabel = label;
        updateStatusChip();
    }

    private String buildStatusText(String androidTag) {
        StringBuilder sb = new StringBuilder();
        sb.append(networkLabel).append("  |  ");
        int pct = batteryLevel;
        if (pct < 0 && batteryManager != null) {
            try {
                pct = batteryManager.getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY);
            } catch (Throwable ignored) {
            }
        }
        if (pct >= 0) {
            sb.append(pct).append('%');
            if (batteryCharging) {
                sb.append(" CHG");
            }
            sb.append("  |  ");
        }
        sb.append(androidTag);
        return sb.toString();
    }

    private void updateStatusChip() {
        if (statusChip == null) {
            return;
        }
        statusChip.setText(buildStatusText("ANDROID " + Build.VERSION.RELEASE));
    }

    private void hideKeyboard() {
        if (searchEdit == null) {
            return;
        }
        InputMethodManager imm = (InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null) {
            imm.hideSoftInputFromWindow(searchEdit.getWindowToken(), 0);
        }
    }

    // ------------------------------------------------------------------ actions

    private void launchEntry(AppEntry entry) {
        Intent intent = new Intent(Intent.ACTION_MAIN);
        intent.addCategory(Intent.CATEGORY_LAUNCHER);
        intent.setComponent(entry.component);
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_RESET_TASK_IF_NEEDED);
        try {
            startActivity(intent);
            return;
        } catch (ActivityNotFoundException first) {
            Intent fallback = getPackageManager().getLaunchIntentForPackage(entry.packageName);
            if (fallback != null) {
                fallback.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                try {
                    startActivity(fallback);
                    return;
                } catch (ActivityNotFoundException ignored) {
                }
            }
        } catch (SecurityException ignored) {
        }
        Toast.makeText(this, "Unable to launch " + entry.label, Toast.LENGTH_SHORT).show();
    }

    private void showAppMenu(final AppEntry entry) {
        final Dialog dialog = new Dialog(this);
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);

        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(16), dp(14), dp(16), dp(10));
        GradientDrawable bg = new GradientDrawable();
        bg.setShape(GradientDrawable.RECTANGLE);
        bg.setCornerRadius(dp(16));
        bg.setColor(0xFF14171D);
        bg.setStroke(dp(1), COL_STROKE);
        box.setBackground(bg);

        LinearLayout head = new LinearLayout(this);
        head.setOrientation(LinearLayout.HORIZONTAL);
        head.setGravity(Gravity.CENTER_VERTICAL);
        ImageView icon = new ImageView(this);
        icon.setImageDrawable(entry.icon);
        head.addView(icon, new LinearLayout.LayoutParams(dp(38), dp(38)));
        LinearLayout titles = new LinearLayout(this);
        titles.setOrientation(LinearLayout.VERTICAL);
        LinearLayout.LayoutParams titlesLp = new LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f);
        titlesLp.leftMargin = dp(12);
        TextView title = label(entry.label, 14f, COL_WHITE, true);
        title.setSingleLine(true);
        title.setEllipsize(android.text.TextUtils.TruncateAt.END);
        TextView sub = label(entry.packageName + (entry.system ? "  /  system" : ""), 9.5f, COL_MUTED, false);
        sub.setSingleLine(true);
        titles.addView(title);
        titles.addView(sub);
        head.addView(titles, titlesLp);
        box.addView(head);

        View divider = new View(this);
        divider.setBackgroundColor(COL_STROKE);
        LinearLayout.LayoutParams dlp = new LinearLayout.LayoutParams(MATCH_PARENT, dp(1));
        dlp.topMargin = dp(12);
        dlp.bottomMargin = dp(4);
        box.addView(divider, dlp);

        box.addView(menuRow("App info", COL_WHITE, new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                dialog.dismiss();
                openAppInfo(entry);
            }
        }));
        if (!entry.system) {
            box.addView(menuRow("Uninstall", COL_RED, new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    dialog.dismiss();
                    uninstallEntry(entry);
                }
            }));
        }

        dialog.setContentView(box);
        dialog.show();
        Window w = dialog.getWindow();
        if (w != null) {
            w.setBackgroundDrawable(new ColorDrawable(0x00000000));
            w.setLayout(dp(310), WRAP_CONTENT);
        }
    }

    private View menuRow(String text, int color, View.OnClickListener listener) {
        TextView row = label(text, 12.5f, color, true);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(10), 0, dp(10), 0);
        row.setBackgroundResource(R.drawable.dock_ripple);
        row.setClickable(true);
        row.setOnClickListener(listener);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(MATCH_PARENT, dp(42));
        row.setLayoutParams(lp);
        return row;
    }

    private void openAppInfo(AppEntry entry) {
        try {
            Intent i = new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS);
            i.setData(Uri.fromParts("package", entry.packageName, null));
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            startActivity(i);
        } catch (ActivityNotFoundException e) {
            Toast.makeText(this, "App info unavailable", Toast.LENGTH_SHORT).show();
        }
    }

    private void uninstallEntry(AppEntry entry) {
        try {
            Intent i = new Intent(Intent.ACTION_DELETE);
            i.setData(Uri.fromParts("package", entry.packageName, null));
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            startActivity(i);
        } catch (ActivityNotFoundException e) {
            Toast.makeText(this, "Uninstall unavailable", Toast.LENGTH_SHORT).show();
        }
    }
}
