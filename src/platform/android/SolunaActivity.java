package org.soluna;

import android.app.ActivityManager;
import android.app.NativeActivity;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.text.InputType;
import android.text.Layout;
import android.text.TextUtils;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyCharacterMap;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.PointerIcon;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputConnectionWrapper;
import android.view.inputmethod.InputMethodManager;
import android.view.inputmethod.TextAttribute;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.PopupWindow;
import android.widget.TextView;

import java.nio.charset.StandardCharsets;

public final class SolunaActivity extends NativeActivity {
	static {
		System.loadLibrary("soluna_android");
	}

	private static native boolean queueText(byte[] text);
	private static native boolean queueKey(int key);
	private static native boolean deleteText(int before, int after, boolean codePoints);
	private static native boolean receiveClipboard(byte[] text);
	private static native void preeditChanged(boolean composing);
	private static native void imeChanged(boolean visible, int height);
	private Editor editor;
	private String taskTitle;
	private Bitmap taskIcon;
	// Hardware key translation is called from the native app thread.
	private int deadKey;

	@Override protected void onCreate(Bundle savedInstanceState) {
		super.onCreate(savedInstanceState);
		editor = new Editor();
		editor.setVisibility(View.GONE);
		addContentView(editor, new FrameLayout.LayoutParams(1, 1));
		// Lua moves the input field. Do not pan or resize the entire game surface as well.
		getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING);
		View decor = getWindow().getDecorView();
		if (Build.VERSION.SDK_INT >= 30) {
			decor.setOnApplyWindowInsetsListener((view, insets) -> {
				int type = WindowInsets.Type.ime();
				reportIme(insets.isVisible(type), insets.getInsets(type).bottom);
				return view.onApplyWindowInsets(insets);
			});
		} else {
			// Android 10 has no separate IME inset. Exclude the persistent navigation bar.
			Rect frame = new Rect();
			int[] location = new int[2];
			decor.getViewTreeObserver().addOnGlobalLayoutListener(() -> {
				WindowInsets insets = decor.getRootWindowInsets();
				if (insets == null || decor.getHeight() == 0) return;
				decor.getWindowVisibleDisplayFrame(frame);
				decor.getLocationOnScreen(location);
				int bottom = location[1] + decor.getHeight() - frame.bottom;
				reportIme(bottom > insets.getStableInsetBottom(), bottom);
			});
		}
	}

	private void reportIme(boolean visible, int bottom) {
		float density = getResources().getDisplayMetrics().density;
		imeChanged(visible, visible ? Math.max(0, Math.round(bottom / density)) : 0);
	}

	public void openUrl(byte[] url) {
		runOnUiThread(() -> {
			try {
				startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(new String(url, StandardCharsets.UTF_8))));
			} catch (ActivityNotFoundException | android.os.FileUriExposedException | SecurityException e) {
				Log.w("Soluna", "Could not open URL: " + e.getClass().getSimpleName());
			}
		});
	}

	@SuppressWarnings("deprecation")
	private void updateTaskDescription() {
		setTaskDescription(new ActivityManager.TaskDescription(taskTitle, taskIcon, 0));
	}

	public void setTaskTitle(byte[] title) {
		runOnUiThread(() -> {
			taskTitle = new String(title, StandardCharsets.UTF_8);
			setTitle(taskTitle);
			updateTaskDescription();
		});
	}

	public void setTaskIcon(byte[] rgba, int width, int height) {
		runOnUiThread(() -> {
			int[] pixels = new int[width * height];
			for (int i = 0, p = 0; i < pixels.length; ++i, p += 4) {
				pixels[i] = Color.argb(rgba[p + 3] & 255, rgba[p] & 255, rgba[p + 1] & 255, rgba[p + 2] & 255);
			}
			taskIcon = Bitmap.createBitmap(pixels, width, height, Bitmap.Config.ARGB_8888);
			updateTaskDescription();
		});
	}

	private static final int[] POINTER_ICONS = {
		PointerIcon.TYPE_ARROW, PointerIcon.TYPE_TEXT, PointerIcon.TYPE_CROSSHAIR,
		PointerIcon.TYPE_HAND, PointerIcon.TYPE_HORIZONTAL_DOUBLE_ARROW, PointerIcon.TYPE_VERTICAL_DOUBLE_ARROW,
		PointerIcon.TYPE_TOP_LEFT_DIAGONAL_DOUBLE_ARROW, PointerIcon.TYPE_TOP_RIGHT_DIAGONAL_DOUBLE_ARROW,
		PointerIcon.TYPE_ALL_SCROLL, PointerIcon.TYPE_NO_DROP,
	};

	public void setMouseCursor(int cursor) {
		runOnUiThread(() -> getWindow().getDecorView().setPointerIcon(
			cursor == 0 ? null : PointerIcon.getSystemIcon(this, POINTER_ICONS[cursor - 1])));
	}

	public void setClipboardText(byte[] bytes) {
		getSystemService(ClipboardManager.class).setPrimaryClip(
			ClipData.newPlainText("Soluna", new String(bytes, StandardCharsets.UTF_8)));
	}

	public void pasteClipboard() {
		// Queue the paste before the native input loop can dispatch the next key.
		ClipData clip = getSystemService(ClipboardManager.class).getPrimaryClip();
		if (clip == null || clip.getItemCount() == 0) return;
		CharSequence text = clip.getItemAt(0).getText();
		if (text == null) return;
		if (!receiveClipboard(text.toString().getBytes(StandardCharsets.UTF_8))) {
			Log.w("Soluna", "Could not deliver clipboard text");
		}
	}

	private static int lookupCharacter(int device, int key, int meta) {
		try {
			return KeyCharacterMap.load(device).get(key, meta);
		} catch (KeyCharacterMap.UnavailableException e) {
			return 0;
		}
	}

	public long keyCharacters(int device, int key, int meta) {
		int character = lookupCharacter(device, key, meta);
		// Some injected keys have a device ID but no usable character map.
		if (character == 0 && device != KeyCharacterMap.VIRTUAL_KEYBOARD && (meta & KeyEvent.META_ALT_ON) == 0) {
			character = lookupCharacter(KeyCharacterMap.VIRTUAL_KEYBOARD, key, meta);
		}
		if ((character & KeyCharacterMap.COMBINING_ACCENT) != 0) {
			deadKey = character & KeyCharacterMap.COMBINING_ACCENT_MASK;
			return 0;
		}
		if (character < 32 || character == 127) return 0;
		if (deadKey == 0) return character;
		int accent = deadKey;
		deadKey = 0;
		int composed = KeyCharacterMap.getDeadChar(accent, character);
		// Keep both characters on the hardware path. The high word holds a separate accent.
		return composed != 0 ? composed : ((long)accent << 32) | character;
	}

	public void setImeRect(boolean visible, float x, float y, float width, float height, int color) {
		runOnUiThread(() -> {
			if (editor == null || isFinishing()) return;
			InputMethodManager ime = getSystemService(InputMethodManager.class);
			if (!visible) {
				editor.clearPreedit();
				ime.hideSoftInputFromWindow(editor.getWindowToken(), 0);
				editor.setVisibility(View.GONE);
				return;
			}
			float density = getResources().getDisplayMetrics().density;
			FrameLayout.LayoutParams layout = (FrameLayout.LayoutParams)editor.getLayoutParams();
			layout.leftMargin = Math.max(0, Math.round(x * density));
			layout.topMargin = Math.max(0, Math.round(y * density));
			layout.width = Math.max(1, Math.round(width * density));
			layout.height = Math.max(1, Math.round(height * density));
			editor.setLayoutParams(layout);
			int foreground = color == 0 ? Color.WHITE : color;
			editor.preedit.setTextColor(foreground);
			editor.preedit.setBackgroundColor(Color.luminance(foreground) > 0.4f ? 0xff202124 : Color.WHITE);
			if (editor.getVisibility() != View.VISIBLE || !editor.hasFocus()) {
				editor.setVisibility(View.VISIBLE);
				// Start input after the editor has been placed at the new field.
				editor.post(() -> {
					if (editor.isShown() && editor.requestFocus()) {
						// A quick hide/show can leave Android serving the old connection.
						if (editor.connection == null) ime.restartInput(editor);
						ime.showSoftInput(editor, InputMethodManager.SHOW_IMPLICIT);
					}
				});
			}
		});
	}

	public void setImeFont(byte[] family, float size) {
		runOnUiThread(() -> {
			if (editor == null) return;
			TextView label = editor.preedit;
			label.setTypeface(family == null ? Typeface.DEFAULT :
				Typeface.create(new String(family, StandardCharsets.UTF_8), Typeface.NORMAL));
			label.setTextSize(TypedValue.COMPLEX_UNIT_DIP, size > 0 ? size : 16);
			editor.setTypeface(label.getTypeface());
			editor.setTextSize(TypedValue.COMPLEX_UNIT_PX, label.getTextSize());
			editor.updatePreedit();
		});
	}

	// Keep the popup near the game caret without covering the insertion point.
	static final class PreeditLayout {
		int left, top;

		void place(int x, int y, int caretHeight, int gap, int width, int height, int windowWidth) {
			left = Math.max(0, Math.min(x, windowWidth - width));
			top = y - gap - height;
			if (top < 0) top = y + caretHeight + gap;
		}
	}

	static final class ImeSelection {
		private boolean inBatch, committed;

		void setBatch(boolean active) {
			inBatch = active;
			committed = false;
		}

		void commit() {
			committed = inBatch;
		}

		// A selection after a commit in the same batch positions the inserted text.
		// Otherwise some IMEs report space bar swipes as steps from position 0.
		int key(int start, int end) {
			if (committed || start != end) return 0;
			if (start == -1) return KeyEvent.KEYCODE_DPAD_LEFT;
			if (start == 1) return KeyEvent.KEYCODE_DPAD_RIGHT;
			return 0;
		}
	}

	// Only the hidden editor owns the input connection. Some IMEs leave the
	// composing text to the app, so show it above the NativeActivity surface.
	private final class Editor extends EditText {
		private int preeditStart, preeditLength, origin;
		private final PreeditLayout box = new PreeditLayout();
		private final ImeSelection selection = new ImeSelection();
		private final EditText preedit = new EditText(SolunaActivity.this) {
			@Override protected void onDraw(Canvas canvas) {
				super.onDraw(canvas);
				// Only mark an insertion inside the composition. The game caret blinks.
				int pos = getSelectionEnd();
				if (pos < 0 || pos == length()) return;
				float x = getPaddingLeft() + getLayout().getPrimaryHorizontal(pos);
				canvas.drawRect(x, getPaddingTop(), x + Editor.this.getWidth(),
					getHeight() - getPaddingBottom(), getPaint());
			}
		};
		private final PopupWindow popup = new PopupWindow(preedit,
			FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT, false);
		private final int[] position = new int[2];
		private InputConnection connection;
		private int session;

		Editor() {
			super(SolunaActivity.this);
			setBackground(null);
			setPadding(0, 0, 0, 0);
			setGravity(Gravity.TOP | Gravity.LEFT);
			setIncludeFontPadding(false);
			setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE);
			setImeOptions(EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_ENTER_ACTION);
			setHorizontallyScrolling(true);
			setCursorVisible(false);
			setTextColor(Color.TRANSPARENT);
			setLongClickable(false);
			setShowSoftInputOnFocus(false);
			setImportantForAutofill(IMPORTANT_FOR_AUTOFILL_NO);
			preedit.setFocusable(false);
			preedit.setImportantForAutofill(IMPORTANT_FOR_AUTOFILL_NO);
			preedit.setSingleLine();
			preedit.setIncludeFontPadding(false);
			preedit.setPaintFlags(preedit.getPaintFlags() | Paint.UNDERLINE_TEXT_FLAG);
			popup.setTouchable(false);
		}

		// Pointer events belong to the game, even during composition.
		@Override public boolean onTouchEvent(MotionEvent event) {
			return false;
		}

		@Override public void onBeginBatchEdit() {
			super.onBeginBatchEdit();
			selection.setBatch(true);
		}

		@Override public void onEndBatchEdit() {
			selection.setBatch(false);
			super.onEndBatchEdit();
		}

		// This editor only holds pending input. Lua inserts a commit at its own caret.
		private boolean applyEdit() {
			int start = BaseInputConnection.getComposingSpanStart(getText());
			int end = BaseInputConnection.getComposingSpanEnd(getText());
			if (start >= 0 && end > start) {
				setPreedit(start, end);
				return true;
			}
			if (length() > 0) {
				if (!queueText(getText().toString().getBytes(StandardCharsets.UTF_8))) {
					if (connection != null) connection.setComposingRegion(0, length());
					setPreedit(0, length());
					Log.w("Soluna", "Could not queue committed IME text");
					return false;
				}
				selection.commit();
				getText().clear();
			}
			setPreedit(0, 0);
			return true;
		}

		private boolean isEditingKey(int key) {
			return (key >= KeyEvent.KEYCODE_DPAD_UP && key <= KeyEvent.KEYCODE_DPAD_RIGHT) ||
				key == KeyEvent.KEYCODE_MOVE_HOME || key == KeyEvent.KEYCODE_MOVE_END ||
				key == KeyEvent.KEYCODE_DEL || key == KeyEvent.KEYCODE_FORWARD_DEL;
		}

		@Override public boolean dispatchKeyEvent(KeyEvent event) {
			int key = event.getKeyCode();
			if (preeditLength == 0 && isEditingKey(key)) {
				if (event.getAction() == KeyEvent.ACTION_DOWN) return queueKey(key);
				if (event.getAction() == KeyEvent.ACTION_UP) return true;
			}
			// A host can inject text directly into the focused view, bypassing the NDK.
			boolean handled = super.dispatchKeyEvent(event);
			if (handled && event.getAction() == KeyEvent.ACTION_DOWN)
				return applyEdit();
			return handled;
		}

		@Override public void scrollTo(int x, int y) {
			super.scrollTo(origin, 0);
		}

		private void setPreedit(int start, int end) {
			int size = end - start;
			if ((size == 0) != (preeditLength == 0)) preeditChanged(size != 0);
			if (size == 0) popup.dismiss();
			preeditStart = start;
			preeditLength = size;
			requestLayout();
		}

		@Override protected void onSelectionChanged(int start, int end) {
			super.onSelectionChanged(start, end);
			if (preedit != null) requestLayout();
		}

		private void updatePreedit() {
			Layout layout = getLayout();
			int cursor = getSelectionEnd();
			if (layout != null && cursor >= 0 && cursor <= length()) {
				// The IME anchor stays at the game caret as the popup scrolls.
				origin = Math.round(layout.getPrimaryHorizontal(cursor));
				scrollTo(0, 0);
			}
			if (preeditLength == 0) return;
			if (!hasFocus() || !hasWindowFocus() || !isShown() ||
					getWidth() == 0 || layout == null || cursor < 0 || preeditStart + preeditLength > length()) {
				popup.dismiss();
				return;
			}
			int gap = Math.round(4 * getResources().getDisplayMetrics().density);
			int windowWidth = getRootView().getWidth();
			String value = TextUtils.substring(getText(), preeditStart, preeditStart + preeditLength);
			if (!TextUtils.equals(preedit.getText(), value)) preedit.setText(value);
			preedit.setSelection(Math.max(0, Math.min(cursor - preeditStart, preedit.length())));
			// Measure the whole word independently of the previous popup width.
			int textWidth = (int)Math.ceil(Layout.getDesiredWidth(value, preedit.getPaint()));
			int width = Math.min(windowWidth, textWidth + gap * 4);
			int height = preedit.getLineHeight() + gap * 2;
			preedit.setPadding(gap * 2, gap, gap * 2, gap);
			getLocationInWindow(position);
			box.place(position[0], position[1], getHeight(), gap, width, height, windowWidth);
			if (popup.isShowing()) {
				popup.update(box.left, box.top, width, height);
			} else {
				popup.setWidth(width);
				popup.setHeight(height);
				popup.showAtLocation(this, Gravity.TOP | Gravity.LEFT, box.left, box.top);
			}
		}

		@Override protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
			super.onLayout(changed, left, top, right, bottom);
			updatePreedit();
		}

		@Override protected void onFocusChanged(boolean focused, int direction, Rect previous) {
			super.onFocusChanged(focused, direction, previous);
			updatePreedit();
		}

		@Override public void onWindowFocusChanged(boolean focused) {
			super.onWindowFocusChanged(focused);
			updatePreedit();
		}

		private void clearPreedit() {
			++session;
			connection = null;
			selection.setBatch(false);
			setPreedit(0, 0);
			getText().clear();
		}

		@Override protected void onDetachedFromWindow() {
			clearPreedit();
			super.onDetachedFromWindow();
		}

		@Override public InputConnection onCreateInputConnection(EditorInfo attributes) {
			InputConnection target = super.onCreateInputConnection(attributes);
			if (target == null) return null;
			// Android can create another connection while the IME still uses the first.
			int currentSession = session;
			connection = new InputConnectionWrapper(target, false) {
				private boolean closed;

				private boolean active() {
					return !closed && currentSession == session && isShown();
				}

				@Override public void closeConnection() {
					if (closed) return;
					closed = true;
					if (connection == this) connection = null;
					if (connection != null && preeditLength != 0) {
						// Closing an old connection would also finish the new composition.
						while (super.endBatchEdit()) {}
					} else {
						super.closeConnection();
					}
				}

				@Override public boolean setSelection(int start, int end) {
					if (!active()) return false;
					if (length() == 0 && preeditLength == 0) {
						int key = selection.key(start, end);
						if (key != 0) return queueKey(key);
					}
					return super.setSelection(start, end);
				}

				@Override public boolean commitText(CharSequence text, int cursor, TextAttribute attr) {
					return commitText(text, cursor);
				}

				@Override public boolean commitText(CharSequence text, int cursor) {
					return active() && super.commitText(text, cursor) && applyEdit();
				}

				@Override public boolean replaceText(int start, int end, CharSequence text, int cursor, TextAttribute attr) {
					return active() && super.replaceText(start, end, text, cursor, attr) && applyEdit();
				}

				@Override public boolean finishComposingText() {
					return active() && super.finishComposingText() && applyEdit();
				}

				@Override public boolean setComposingText(CharSequence text, int cursor) {
					return active() && super.setComposingText(text, cursor) && applyEdit();
				}

				@Override public boolean setComposingText(CharSequence text, int cursor, TextAttribute attr) {
					return setComposingText(text, cursor);
				}

				@Override public boolean setComposingRegion(int start, int end) {
					if (!active()) return false;
					start = Math.min(length(), Math.max(0, start));
					end = Math.min(length(), Math.max(0, end));
					return start == end ? finishComposingText() : super.setComposingRegion(start, end);
				}

				@Override public boolean setComposingRegion(int start, int end, TextAttribute attr) {
					return setComposingRegion(start, end);
				}

				@Override public boolean deleteSurroundingText(int before, int after) {
					return active() && deleteText(before, after, false);
				}

				@Override public boolean deleteSurroundingTextInCodePoints(int before, int after) {
					return active() && deleteText(before, after, true);
				}

				@Override public boolean sendKeyEvent(KeyEvent event) {
					if (!active()) return false;
					String text = event.getCharacters();
					if (text != null) return commitText(text, 1);
					if (isEditingKey(event.getKeyCode())) return Editor.this.dispatchKeyEvent(event);
					return super.sendKeyEvent(event);
				}

				@Override public boolean performContextMenuAction(int id) {
					if (!active()) return false;
					if (id != android.R.id.paste) return super.performContextMenuAction(id);
					pasteClipboard();
					return true;
				}
			};
			// Some host IMEs never subscribe to cursor updates. Use EditText's
			// own screen transform and keep it tracking the field across layouts.
			InputConnection current = connection;
			post(() -> {
				if (connection == current && hasFocus()) {
					current.requestCursorUpdates(InputConnection.CURSOR_UPDATE_IMMEDIATE |
						InputConnection.CURSOR_UPDATE_MONITOR);
				}
			});
			return connection;
		}
	}
}
