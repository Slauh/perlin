package io.perlin.client;

import android.app.Activity;
import android.graphics.Color;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

// Shows how far a video export is. The game itself draws nothing into its window meanwhile.
final class ExportScreen {
    private final Activity activity;
    private volatile boolean cancelled = false;
    private FrameLayout shade;
    private TextView label;
    private ProgressBar bar;

    ExportScreen(Activity activity) {
        this.activity = activity;
    }

    boolean takeCancel() {
        boolean result = cancelled;
        cancelled = false;
        return result;
    }

    void show(final String text, final int permille) {
        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                if (text.isEmpty()) {
                    close();
                    return;
                }
                if (shade == null)
                    open();
                label.setText(text);
                bar.setProgress(permille);
            }
        });
    }

    private void close() {
        cancelled = false;
        if (shade != null && shade.getParent() instanceof ViewGroup)
            ((ViewGroup) shade.getParent()).removeView(shade);
        shade = null;
    }

    private int dp(float value) {
        return Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value,
                activity.getResources().getDisplayMetrics()));
    }

    private void open() {
        label = new TextView(activity);
        label.setTextColor(Color.WHITE);
        label.setTextSize(16);
        label.setGravity(Gravity.CENTER);

        bar = new ProgressBar(activity, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(1000);

        Button cancel = new Button(activity);
        cancel.setText("Cancel");
        cancel.setOnClickListener(view -> cancelled = true);

        LinearLayout panel = new LinearLayout(activity);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackgroundColor(Color.rgb(31, 32, 36));
        panel.setPadding(dp(20), dp(20), dp(20), dp(12));
        LinearLayout.LayoutParams wide = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        wide.topMargin = dp(12);
        panel.addView(label);
        panel.addView(bar, wide);
        panel.addView(cancel, wide);

        shade = new FrameLayout(activity);
        shade.setBackgroundColor(Color.argb(150, 0, 0, 0));
        shade.setClickable(true);
        shade.addView(panel, new FrameLayout.LayoutParams(dp(360), ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.CENTER));
        activity.addContentView(shade, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
    }
}
