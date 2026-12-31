package com.vexora.home;

import android.content.Context;
import android.os.SystemClock;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.view.animation.DecelerateInterpolator;
import android.widget.BaseAdapter;
import android.widget.ImageView;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.List;

/** Grid adapter for app tiles with staggered entrance animation. */
final class AppAdapter extends BaseAdapter {

    interface Listener {
        void onEntryClick(AppEntry entry, View cell);

        void onEntryLongClick(AppEntry entry, View cell);
    }

    private final LayoutInflater inflater;
    private final Listener listener;
    private final float density;
    private final List<AppEntry> items = new ArrayList<AppEntry>();
    private long animUntil;

    AppAdapter(Context context, Listener listener) {
        this.inflater = LayoutInflater.from(context);
        this.listener = listener;
        this.density = context.getResources().getDisplayMetrics().density;
    }

    void setItems(List<AppEntry> entries, boolean animate) {
        items.clear();
        if (entries != null) {
            items.addAll(entries);
        }
        if (animate) {
            replayEntrance();
        } else {
            animUntil = 0L;
            notifyDataSetChanged();
        }
    }

    void replayEntrance() {
        animUntil = SystemClock.uptimeMillis() + 700L;
        notifyDataSetChanged();
    }

    @Override
    public int getCount() {
        return items.size();
    }

    @Override
    public AppEntry getItem(int position) {
        return items.get(position);
    }

    @Override
    public long getItemId(int position) {
        return position;
    }

    @Override
    public View getView(int position, View convertView, ViewGroup parent) {
        View cell = convertView;
        if (cell == null) {
            cell = inflater.inflate(R.layout.item_app, parent, false);
            Ui.pressScale(cell);
        }
        final AppEntry entry = items.get(position);
        ImageView icon = (ImageView) cell.findViewById(R.id.app_icon);
        TextView label = (TextView) cell.findViewById(R.id.app_label);
        icon.setImageDrawable(entry.icon);
        label.setText(entry.label);
        cell.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                listener.onEntryClick(entry, v);
            }
        });
        cell.setOnLongClickListener(new View.OnLongClickListener() {
            @Override
            public boolean onLongClick(View v) {
                listener.onEntryLongClick(entry, v);
                return true;
            }
        });

        cell.animate().cancel();
        cell.setScaleX(1f);
        cell.setScaleY(1f);
        if (SystemClock.uptimeMillis() < animUntil && position < 18) {
            cell.setAlpha(0f);
            cell.setTranslationY(14f * density);
            cell.animate()
                    .alpha(1f)
                    .translationY(0f)
                    .setStartDelay(Math.min(position, 11) * 22L)
                    .setDuration(240L)
                    .setInterpolator(new DecelerateInterpolator(1.6f))
                    .start();
        } else {
            cell.setAlpha(1f);
            cell.setTranslationY(0f);
        }
        return cell;
    }
}
