package com.gbsolo.legacy;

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
}
