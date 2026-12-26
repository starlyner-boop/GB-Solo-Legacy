package com.gbsolo.legacy;

import android.app.UiModeManager;
import android.content.Context;
import android.content.res.Configuration;
import android.os.Build;
import android.provider.Settings;
import android.view.KeyEvent;

import org.libsdl.app.SDLActivity;

public final class GameActivity extends SDLActivity {
    /* Touche Retour : selon la version d'Android et le mode de navigation
     * (boutons ou gestes), elle arrive comme un événement clavier ou seulement
     * comme onBackPressed. Dans les deux cas on l'envoie au code natif comme
     * SDL_SCANCODE_AC_BACK (menu en jeu, retour dans le lanceur). */
    private static void sendBack() {
        SDLActivity.onNativeKeyDown(KeyEvent.KEYCODE_BACK);
        SDLActivity.onNativeKeyUp(KeyEvent.KEYCODE_BACK);
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK) {
            if (event.getAction() == KeyEvent.ACTION_UP && !event.isCanceled()) sendBack();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public void onBackPressed() {
        sendBack();
    }

    /* Réglages du téléphone, lus par le lanceur (look.cpp) : 1 = thème sombre,
     * 2 = animations désactivées, 4 = contraste élevé. */
    public static int uiFlags() {
        final Context c = getContext();
        if (c == null) return 0;
        int f = 0;
        final int night = c.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK;
        if (night == Configuration.UI_MODE_NIGHT_YES) f |= 1;
        if (Settings.Global.getFloat(c.getContentResolver(), Settings.Global.ANIMATOR_DURATION_SCALE, 1f) == 0f) f |= 2;
        if (Build.VERSION.SDK_INT >= 34) {
            final UiModeManager m = (UiModeManager) c.getSystemService(Context.UI_MODE_SERVICE);
            if (m != null && m.getContrast() >= 0.5f) f |= 4;
        }
        return f;
    }
}
