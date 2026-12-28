package org.soluna;

import android.view.KeyEvent;

public final class InputTest {
	public static void main(String[] args) {
		SolunaActivity.ImeSelection selection = new SolunaActivity.ImeSelection();
		selection.commit();
		assert selection.key(-1, -1) == KeyEvent.KEYCODE_DPAD_LEFT;
		assert selection.key(1, 1) == KeyEvent.KEYCODE_DPAD_RIGHT;
		assert selection.key(0, 1) == 0 && selection.key(2, 2) == 0;

		// An IME can commit "()" and place its cursor between the parentheses.
		selection.setBatch(true);
		assert selection.key(1, 1) == KeyEvent.KEYCODE_DPAD_RIGHT;
		selection.commit();
		assert selection.key(1, 1) == 0 && selection.key(-1, -1) == 0;
		selection.setBatch(false);
		assert selection.key(1, 1) == KeyEvent.KEYCODE_DPAD_RIGHT;

		// The popup never needs to open a gap between committed characters.
		SolunaActivity.PreeditLayout box = new SolunaActivity.PreeditLayout();
		box.place(80, 400, 24, 6, 100, 36, 540);
		assert box.left == 80 && box.top == 358;
		box.place(510, 10, 24, 6, 100, 36, 540);
		assert box.left == 440 && box.top == 40;
		box.place(510, 400, 24, 6, 540, 36, 540);
		assert box.left == 0 && box.top == 358;
	}
}
