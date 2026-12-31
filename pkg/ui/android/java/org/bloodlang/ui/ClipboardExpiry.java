package org.bloodlang.ui;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

/**
 * The time of a copied secret is over, and the app may be gone or frozen. An app that copies secrets has it in its manifest:
 * {@code <receiver android:name="org.bloodlang.ui.ClipboardExpiry" android:exported="false"/>}. Without it a secret goes by the timer of the
 * process alone, or when the app has the focus again.
 */
public final class ClipboardExpiry extends BroadcastReceiver {
    @Override public void onReceive(Context c, Intent i) { BloodClipboard.expired(c, i.getStringExtra("org.bloodlang.ui.clip")); }
}
