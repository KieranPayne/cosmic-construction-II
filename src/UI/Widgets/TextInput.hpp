#pragma once
// TextInput.hpp - an HTML <input>-style text field for SFML 3.
//
// Usage (per frame):
//     InputState in = input.ProcessEvents(window);
//     TextInput::Capture cap = field.Update(in);   // cap.keyboard / cap.mouse
//     if (!cap.keyboard) { /* feed `in` to the game */ }
//     field.Draw(window);
//
// Notes:
//  - Place this file next to InputState.hpp.
//  - Values are treated as byte strings (ASCII / Latin-1). Your Input.cpp does
//    `typedText += t->unicode;` which truncates char32_t to char, so that is
//    all the input pipeline can deliver at the moment.
//  - Key repeat (holding backspace, arrows...) relies on the OS key-repeat
//    events that SFML puts into InputState::keysPressed.
//  - Draw() assumes the target's current view maps 1 unit to 1 pixel (which is
//    what your resize handler sets up).

#include "../../Core/PCH.hpp"
#include "../../Input/Input.hpp"
#include <regex>
#include <cstring>
class TextInput
{
public:
	enum class Type
	{
		Text,
		Password,
		Number,
		Integer,
		Email
	};
	// What the field wants to swallow this frame.
	struct Capture
	{
		bool keyboard = false; // field is focused: don't feed keys/typed text to the game
		bool mouse = false;	   // mouse is over the field or dragging a selection
	};

	explicit TextInput(const sf::Font *font, unsigned int characterSize = 16)
		: font_(font), characterSize_(characterSize)
	{
	}

	// ---------------------------------------------------------------- layout
	void SetFont(const sf::Font *font)
	{
		font_ = font;
		xsDirty_ = true;
	}
	void SetCharacterSize(unsigned int size)
	{
		characterSize_ = size;
		xsDirty_ = true;
	}
	void SetPosition(sf::Vector2f position) { position_ = position; }
	void SetSize(sf::Vector2f size) { size_ = size; }
	// When true the field grows to fit its text; SetSize() acts as the minimum size.
	void SetFitContent(bool fit) { fitContent_ = fit; }
	void SetBackgroundColor(sf::Color color) { background_ = color; }
	void SetTextColor(sf::Color color) { textColor_ = color; }

	sf::Vector2f GetPosition() const { return position_; }
	sf::Vector2f GetSize() const { return EffectiveSize(); }

	// ------------------------------------------------- HTML <input> attributes
	void SetType(Type type)
	{
		type_ = type;
		value_ = Normalize(Sanitize(value_));
		caret_ = anchor_ = std::min(caret_, value_.size());
		xsDirty_ = true;
	}

	Type GetType() const { return type_; }

	// Like input.value = "...": does not fire onInput/onChange.
	void SetValue(const std::string &value)
	{
		value_ = Normalize(Sanitize(value));
		caret_ = anchor_ = value_.size();
		xsDirty_ = true;
		undo_.clear();
		redo_.clear();
		lastEdit_ = 0;
	}
	const std::string &GetValue() const { return value_; }

	void SetPlaceholder(const std::string &placeholder) { placeholder_ = placeholder; }
	const std::string &GetPlaceholder() const { return placeholder_; }

	void SetName(const std::string &name) { name_ = name; }
	const std::string &GetName() const { return name_; }

	void SetMaxLength(std::optional<size_t> maxLength) { maxLength_ = maxLength; }
	std::optional<size_t> GetMaxLength() const { return maxLength_; }
	void SetMinLength(std::optional<size_t> minLength) { minLength_ = minLength; }
	std::optional<size_t> GetMinLength() const { return minLength_; }

	void SetReadOnly(bool readOnly) { readOnly_ = readOnly; }
	bool GetReadOnly() const { return readOnly_; }
	void SetDisabled(bool disabled)
	{
		disabled_ = disabled;
		if (disabled_)
		{
			Blur();
		}
	}
	bool GetDisabled() const { return disabled_; }
	void SetRequired(bool required) { required_ = required; }
	bool GetRequired() const { return required_; }
	void SetAutofocus(bool autofocus)
	{
		autofocus_ = autofocus;
		autofocusDone_ = false;
	}
	bool GetAutofocus() const { return autofocus_; }

	// Regular expression the whole value must match (like the pattern attribute).
	void SetPattern(const std::string &pattern) { pattern_ = pattern; }
	const std::string &GetPattern() const { return pattern_; }

	// type=number attributes
	void SetMin(std::optional<double> min) { min_ = min; }
	std::optional<double> GetMin() const { return min_; }
	void SetMax(std::optional<double> max) { max_ = max; }
	std::optional<double> GetMax() const { return max_; }
	void SetStep(double step) { step_ = step > 0.0 ? step : 1.0; }
	double GetStep() const { return step_; }

	// ------------------------------------------------------------- DOM methods
	void Focus()
	{
		if (focused_ || disabled_)
		{
			return;
		}
		focused_ = true;
		valueAtFocus_ = value_;
		ResetBlink();
	}
	void Blur()
	{
		if (!focused_)
		{
			return;
		}
		focused_ = false;
		dragging_ = false;
		Commit();
	}
	bool IsFocused() const { return focused_; }

	void Select()
	{
		anchor_ = 0;
		caret_ = value_.size();
		ResetBlink();
	}
	void SetSelectionRange(size_t start, size_t end)
	{
		start = std::min(start, value_.size());
		end = std::min(end, value_.size());
		anchor_ = std::min(start, end);
		caret_ = std::max(start, end);
		ResetBlink();
	}
	size_t GetSelectionStart() const { return std::min(anchor_, caret_); }
	size_t GetSelectionEnd() const { return std::max(anchor_, caret_); }

	// Equivalent of input.checkValidity(): required, min/maxlength, pattern,
	// number range/step, email format.
	bool CheckValidity() const
	{
		if (value_.empty())
		{
			return !required_;
		}
		if (minLength_ && value_.size() < *minLength_)
		{
			return false;
		}
		if (maxLength_ && value_.size() > *maxLength_)
		{
			return false;
		}
		if (!pattern_.empty())
		{
			try
			{
				if (!std::regex_match(value_, std::regex(pattern_)))
				{
					return false;
				}
			}
			catch (const std::regex_error &)
			{
				// invalid pattern attributes are ignored, as in browsers
			}
		}
		if (type_ == Type::Number)
		{
			char *end = nullptr;
			double v = std::strtod(value_.c_str(), &end);
			if (end == value_.c_str() || *end != '\0' || !std::isfinite(v))
			{
				return false;
			}
			if (min_ && v < *min_)
			{
				return false;
			}
			if (max_ && v > *max_)
			{
				return false;
			}
			double base = min_.value_or(0.0);
			double r = (v - base) / step_;
			if (std::abs(r - std::round(r)) > 1e-7)
			{
				return false;
			}
		}
		if (type_ == Type::Email)
		{
			static const std::regex email(R"([^@\s]+@[^@\s.]+(\.[^@\s.]+)*)");
			if (!std::regex_match(value_, email))
			{
				return false;
			}
		}
		if (type_ == Type::Integer)
		{
			char *end = nullptr;
			long long v = std::strtoll(value_.c_str(), &end, 10);
			if (end == value_.c_str() || *end != '\0')
			{
				return false;
			}
			if (min_ && static_cast<double>(v) < *min_)
			{
				return false;
			}
			if (max_ && static_cast<double>(v) > *max_)
			{
				return false;
			}
		}	
		return true;
	}

	// ------------------------------------------------------------------ events
	// "input" event: fires on every user edit.
	void SetOnInput(std::function<void(const std::string &)> callback) { onInput_ = std::move(callback); }
	// "change" event: fires on Enter or when focus is lost, if the value changed.
	void SetOnChange(std::function<void(const std::string &)> callback) { onChange_ = std::move(callback); }

	// ------------------------------------------------------------- per frame
	Capture Update(InputState &input)
	{
		Capture cap;
		if (autofocus_ && !autofocusDone_)
		{
			autofocusDone_ = true;
			Focus();
		}
		if (disabled_)
		{
			Blur();
			return cap;
		}

		const bool shift = input.Down(sf::Keyboard::Key::LShift) || input.Down(sf::Keyboard::Key::RShift);
		const bool ctrl = input.Down(sf::Keyboard::Key::LControl) || input.Down(sf::Keyboard::Key::RControl) ||
						  input.Down(sf::Keyboard::Key::LSystem) || input.Down(sf::Keyboard::Key::RSystem);

		// ------------------------------------------------------------ mouse
		sf::FloatRect rect(position_, EffectiveSize());
		const bool hover = !input.mouseIsBlocked && rect.contains(input.mousePosition);
		const float textX = position_.x + kPad - scrollX_;

		if (!input.mouseIsBlocked && input.Pressed(sf::Mouse::Button::Left))
		{
			if (hover)
			{
				Focus();
				MouseDown(input.mousePosition, textX, shift);
			}
			else
			{
				Blur();
			}
		}
		else if (dragging_)
		{
			if (input.Down(sf::Mouse::Button::Left))
			{
				if (input.mousePositionDelta != sf::Vector2f())
				{
					caret_ = IndexAtX(input.mousePosition.x - textX);
					ResetBlink();
				}
			}
			else
			{
				dragging_ = false;
			}
		}
		cap.mouse = hover || dragging_;

		// --------------------------------------------------------- keyboard
		if (focused_)
		{
			cap.keyboard = true;
			HandleKeys(input, ctrl, shift);
			if (!ctrl && !readOnly_ && !input.typedText.empty())
			{
				ReplaceSelection(input.typedText, 1);
			}
		}

		EnsureCaretVisible();
		return cap;
	}

	void Draw(sf::RenderTarget &target) const
	{
		const sf::Vector2f sz = EffectiveSize();

		sf::Color bg = background_;
		sf::Color fg = textColor_;
		if (disabled_)
		{
			bg.a = static_cast<std::uint8_t>(bg.a * 0.6f);
			fg.a = static_cast<std::uint8_t>(fg.a * 0.5f);
		}

		sf::RectangleShape box(sz);
		box.setPosition(position_);
		box.setFillColor(bg);
		box.setOutlineThickness(-1.f);
		sf::Color border = focused_ ? sf::Color(51, 144, 255) : sf::Color(textColor_.r, textColor_.g, textColor_.b, 100);
		box.setOutlineColor(border);
		target.draw(box);

		if (!font_)
		{
			return;
		}

		// Clip everything else to the inside of the box using a sub-viewport.
		const sf::View previousView = target.getView();
		const sf::Vector2f ts(target.getSize());
		const sf::Vector2f innerPos = position_ + sf::Vector2f(1.f, 1.f);
		const sf::Vector2f innerSize = sz - sf::Vector2f(2.f, 2.f);
		sf::View clip(sf::FloatRect(innerPos, innerSize));
		clip.setViewport(sf::FloatRect({innerPos.x / ts.x, innerPos.y / ts.y}, {innerSize.x / ts.x, innerSize.y / ts.y}));
		target.setView(clip);

		const float lineH = LineHeight();
		const float ox = position_.x + kPad - scrollX_;
		const float oy = position_.y + (sz.y - lineH) * 0.5f;
		const std::vector<float> &xs = Xs();

		if (focused_ && caret_ != anchor_)
		{
			size_t lo = GetSelectionStart();
			size_t hi = GetSelectionEnd();
			sf::RectangleShape sel({xs[hi] - xs[lo], lineH});
			sel.setPosition({ox + xs[lo], oy});
			sel.setFillColor(sf::Color(51, 144, 255, 110));
			target.draw(sel);
		}

		if (value_.empty())
		{
			if (!placeholder_.empty())
			{
				sf::Text p(*font_, placeholder_, characterSize_);
				p.setFillColor(sf::Color(fg.r, fg.g, fg.b, static_cast<std::uint8_t>(fg.a / 2)));
				p.setPosition({ox, oy});
				target.draw(p);
			}
		}
		else
		{
			sf::Text t(*font_, Display(), characterSize_);
			t.setFillColor(fg);
			t.setPosition({ox, oy});
			target.draw(t);
		}

		if (focused_ && caret_ == anchor_ && (blinkClock_.getElapsedTime().asMilliseconds() / 530) % 2 == 0)
		{
			sf::RectangleShape c({1.f, lineH});
			c.setPosition({std::floor(ox + xs[caret_]), oy});
			c.setFillColor(fg);
			target.draw(c);
		}

		target.setView(previousView);
	}

private:
	static constexpr float kPad = 4.f;

	struct Snapshot
	{
		std::string value;
		size_t caret;
		size_t anchor;
	};

	// layout / look
	const sf::Font *font_;
	unsigned int characterSize_;
	sf::Vector2f position_{0.f, 0.f};
	sf::Vector2f size_{200.f, 28.f};
	bool fitContent_ = false;
	sf::Color background_ = sf::Color::White;
	sf::Color textColor_ = sf::Color::Black;

	// attributes
	Type type_ = Type::Text;
	std::string value_;
	std::string placeholder_;
	std::string name_;
	std::string pattern_;
	std::optional<size_t> maxLength_;
	std::optional<size_t> minLength_;
	std::optional<double> min_;
	std::optional<double> max_;
	double step_ = 1.0;
	bool readOnly_ = false;
	bool disabled_ = false;
	bool required_ = false;
	bool autofocus_ = false;
	bool autofocusDone_ = false;

	// state
	bool focused_ = false;
	bool dragging_ = false;
	size_t caret_ = 0;	// moving end of the selection
	size_t anchor_ = 0; // fixed end of the selection
	float scrollX_ = 0.f;
	std::string valueAtFocus_;
	sf::Clock blinkClock_;
	sf::Clock clickClock_;
	sf::Vector2f lastClickPos_{-100.f, -100.f};
	int clickCount_ = 0;
	std::vector<Snapshot> undo_;
	std::vector<Snapshot> redo_;
	int lastEdit_ = 0; // 0 none, 1 typing, 2 deleting, 3 other

	// callbacks
	std::function<void(const std::string &)> onInput_;
	std::function<void(const std::string &)> onChange_;

	// cached glyph boundaries of the displayed string
	mutable std::vector<float> xs_;
	mutable bool xsDirty_ = true;

	// --------------------------------------------------------------- metrics
	float LineHeight() const
	{
		return font_ ? font_->getLineSpacing(characterSize_) : static_cast<float>(characterSize_);
	}

	std::string Display() const
	{
		return type_ == Type::Password ? std::string(value_.size(), '*') : value_;
	}

	// x offset (relative to text origin) of every caret position 0..size
	const std::vector<float> &Xs() const
	{
		if (xsDirty_)
		{
			xs_.clear();
			const std::string d = Display();
			if (font_)
			{
				sf::Text t(*font_, d, characterSize_);
				for (size_t i = 0; i <= d.size(); i++)
				{
					xs_.push_back(t.findCharacterPos(i).x);
				}
			}
			else
			{
				xs_.assign(d.size() + 1, 0.f);
			}
			xsDirty_ = false;
		}
		return xs_;
	}

	sf::Vector2f EffectiveSize() const
	{
		if (!fitContent_)
		{
			return size_;
		}
		return {std::max(size_.x, Xs().back() + 2.f * kPad + 2.f), std::max(size_.y, LineHeight() + 2.f * kPad)};
	}

	size_t IndexAtX(float localX) const
	{
		const std::vector<float> &xs = Xs();
		for (size_t i = 0; i + 1 < xs.size(); i++)
		{
			if (localX < (xs[i] + xs[i + 1]) * 0.5f)
			{
				return i;
			}
		}
		return xs.size() - 1;
	}

	void EnsureCaretVisible()
	{
		const float inner = EffectiveSize().x - 2.f * kPad;
		const std::vector<float> &xs = Xs();
		const float cx = xs[std::min(caret_, xs.size() - 1)];
		if (cx - scrollX_ > inner)
		{
			scrollX_ = cx - inner;
		}
		if (cx - scrollX_ < 0.f)
		{
			scrollX_ = cx;
		}
		const float maxScroll = std::max(0.f, xs.back() - inner + 1.f);
		scrollX_ = std::clamp(scrollX_, 0.f, maxScroll);
	}

	void ResetBlink() { blinkClock_.restart(); }

	// ----------------------------------------------------------- text helpers
	static int CharClass(char c)
	{
		unsigned char u = static_cast<unsigned char>(c);
		if (std::isspace(u))
		{
			return 0;
		}
		if (std::isalnum(u) || c == '_' || u >= 128)
		{
			return 1;
		}
		return 2;
	}

	size_t PrevWord(size_t i) const
	{
		if (type_ == Type::Password)
		{
			return 0;
		}
		while (i > 0 && CharClass(value_[i - 1]) == 0)
		{
			--i;
		}
		if (i > 0)
		{
			int cls = CharClass(value_[i - 1]);
			while (i > 0 && CharClass(value_[i - 1]) == cls)
			{
				--i;
			}
		}
		return i;
	}

	size_t NextWord(size_t i) const
	{
		const size_t n = value_.size();
		if (type_ == Type::Password)
		{
			return n;
		}
		if (i < n && CharClass(value_[i]) != 0)
		{
			int cls = CharClass(value_[i]);
			while (i < n && CharClass(value_[i]) == cls)
			{
				++i;
			}
		}
		while (i < n && CharClass(value_[i]) == 0)
		{
			++i;
		}
		return i;
	}

	static bool IsIntegerType(Type type)
	{
		return type == Type::Integer;
	}

	static bool IsNumericType(Type type)
	{
		return type == Type::Number || type == Type::Integer;
	}

	// Strips control characters; for numeric fields also anything invalid for that type.
	std::string Sanitize(const std::string &s) const
	{
		std::string out;
		out.reserve(s.size());
		for (char c : s)
		{
			unsigned char u = static_cast<unsigned char>(c);
			if (u < 32 || u == 127)
			{
				continue;
			}
			if (type_ == Type::Integer && !std::isdigit(u))
			{
				continue;
			}
			if (type_ == Type::Number && !std::strchr("0123456789+-.eE", c))
			{
				continue;
			}
			out.push_back(c);
		}
		return out;
	}

	// Normalizes type-specific formatting (e.g., strips leading zeros on integers)
	// and enforces maxLength_.
	std::string Normalize(std::string s, size_t *strippedLeading = nullptr) const
	{
		if (strippedLeading)
		{
			*strippedLeading = 0;
		}
		if (type_ == Type::Integer && s.size() > 1)
		{
			const size_t firstNonZero = s.find_first_not_of('0');
			const size_t stripCount = (firstNonZero == std::string::npos) ? (s.size() - 1) : firstNonZero;
			if (stripCount > 0)
			{
				s.erase(0, stripCount);
				if (strippedLeading)
				{
					*strippedLeading = stripCount;
				}
			}
		}
		if (maxLength_ && s.size() > *maxLength_)
		{
			s.resize(*maxLength_);
		}
		return s;
	}

	void ReplaceSelection(const std::string &text, int kind)
	{
		const std::string ins = Sanitize(text);
		const size_t lo = GetSelectionStart();
		const size_t hi = GetSelectionEnd();
		if (ins.empty() && lo == hi)
		{
			return;
		}

		std::string next = value_;
		next.replace(lo, hi - lo, ins);

		size_t strippedLeading = 0;
		next = Normalize(std::move(next), &strippedLeading);

		const size_t rawCaret = lo + ins.size();
		const size_t nextCaret = std::min(next.size(), rawCaret > strippedLeading ? rawCaret - strippedLeading : 0);

		if (next == value_ && nextCaret == caret_ && nextCaret == anchor_)
		{
			return;
		}

		PushUndo(kind);
		value_ = std::move(next);
		caret_ = anchor_ = nextCaret;
		Modified();
	}

	void StepNumber(int direction)
	{
		if (readOnly_)
		{
			return;
		}
		if (type_ == Type::Integer)
		{
			char *end = nullptr;
			long long cur = std::strtoll(value_.c_str(), &end, 10);
			if (value_.empty() || end == value_.c_str() || *end != '\0')
			{
				cur = 0;
			}
			const long long step = std::max(1LL, static_cast<long long>(std::llround(step_)));
			const long long minVal = min_ ? static_cast<long long>(std::ceil(*min_)) : 0LL;
			long long next = std::max(minVal, cur + direction * step);
			if (max_)
			{
				next = std::min(next, static_cast<long long>(std::floor(*max_)));
			}
			std::string formatted = std::to_string(next);
			if (maxLength_ && formatted.size() > *maxLength_)
			{
				return;
			}
			PushUndo(3);
			value_ = std::move(formatted);
			caret_ = anchor_ = value_.size();
			Modified();
			return;
		}

		char *end = nullptr;
		double cur = std::strtod(value_.c_str(), &end);
		if (value_.empty() || end == value_.c_str() || *end != '\0')
		{
			cur = 0.0;
		}
		double next = cur + direction * step_;
		if (min_)
		{
			next = std::max(next, *min_);
		}
		if (max_)
		{
			next = std::min(next, *max_);
		}
		char buf[64];
		std::snprintf(buf, sizeof(buf), "%.15g", next);
		PushUndo(3);
		value_ = buf;
		caret_ = anchor_ = value_.size();
		Modified();
	}

	// --------------------------------------------------------------- editing
	Snapshot Snap() const { return {value_, caret_, anchor_}; }

	void PushUndo(int kind)
	{
		if (kind == 3 || kind != lastEdit_)
		{
			undo_.push_back(Snap());
			if (undo_.size() > 100)
			{
				undo_.erase(undo_.begin());
			}
		}
		redo_.clear();
		lastEdit_ = kind;
	}

	void Restore(const Snapshot &s)
	{
		value_ = s.value;
		caret_ = std::min(s.caret, value_.size());
		anchor_ = std::min(s.anchor, value_.size());
		Modified();
		lastEdit_ = 0;
	}

	void Modified()
	{
		xsDirty_ = true;
		ResetBlink();
		if (onInput_)
		{
			onInput_(value_);
		}
	}

	void Commit()
	{
		if (value_ != valueAtFocus_)
		{
			valueAtFocus_ = value_;
			if (onChange_)
			{
				onChange_(value_);
			}
		}
	}


	void MouseDown(sf::Vector2f pos, float textX, bool shift)
	{
		const bool quick = clickClock_.getElapsedTime().asMilliseconds() < 400 &&
						   std::abs(pos.x - lastClickPos_.x) < 4.f && std::abs(pos.y - lastClickPos_.y) < 4.f;
		clickCount_ = quick ? clickCount_ % 3 + 1 : 1;
		clickClock_.restart();
		lastClickPos_ = pos;

		const size_t idx = IndexAtX(pos.x - textX);
		if (clickCount_ == 1)
		{
			caret_ = idx;
			if (!shift)
			{
				anchor_ = idx;
			}
			dragging_ = true;
		}
		else if (clickCount_ == 2 && type_ != Type::Password && !value_.empty())
		{
			size_t ref = std::min(idx, value_.size() - 1);
			int cls = CharClass(value_[ref]);
			size_t s = ref;
			size_t e = ref;
			while (s > 0 && CharClass(value_[s - 1]) == cls)
			{
				--s;
			}
			while (e < value_.size() && CharClass(value_[e]) == cls)
			{
				++e;
			}
			anchor_ = s;
			caret_ = e;
			dragging_ = true;
		}
		else
		{
			anchor_ = 0;
			caret_ = value_.size();
		}
		lastEdit_ = 0;
		ResetBlink();
	}

	void HandleKeys(InputState &input, bool ctrl, bool shift)
	{
		using K = sf::Keyboard::Key;
		const size_t n = value_.size();
		const bool hasSel = caret_ != anchor_;

		auto move = [&](size_t pos)
		{
			caret_ = std::min(pos, value_.size());
			if (!shift)
			{
				anchor_ = caret_;
			}
			lastEdit_ = 0;
			ResetBlink();
		};

		if (input.Pressed(K::Left))
		{
			if (hasSel && !shift && !ctrl)
			{
				move(GetSelectionStart());
			}
			else
			{
				move(ctrl ? PrevWord(caret_) : (caret_ > 0 ? caret_ - 1 : 0));
			}
		}
		if (input.Pressed(K::Right))
		{
			if (hasSel && !shift && !ctrl)
			{
				move(GetSelectionEnd());
			}
			else
			{
				move(ctrl ? NextWord(caret_) : caret_ + 1);
			}
		}
		if (input.Pressed(K::Home))
		{
			move(0);
		}
		if (input.Pressed(K::End))
		{
			move(n);
		}
		if (input.Pressed(K::Up))
		{
			type_ == Type::Number ? StepNumber(+1) : move(0);
		}
		if (input.Pressed(K::Down))
		{
			type_ == Type::Number ? StepNumber(-1) : move(value_.size());
		}

		if (ctrl && input.Pressed(K::A))
		{
			Select();
		}
		if (ctrl && input.Pressed(K::C) && hasSel && type_ != Type::Password)
		{
			sf::Clipboard::setString(value_.substr(GetSelectionStart(), GetSelectionEnd() - GetSelectionStart()));
		}
		if (ctrl && input.Pressed(K::X) && hasSel && type_ != Type::Password && !readOnly_)
		{
			sf::Clipboard::setString(value_.substr(GetSelectionStart(), GetSelectionEnd() - GetSelectionStart()));
			ReplaceSelection("", 3);
		}
		if (ctrl && input.Pressed(K::V) && !readOnly_)
		{
			ReplaceSelection(sf::Clipboard::getString().toAnsiString(), 3);
		}
		if (ctrl && !readOnly_ && input.Pressed(K::Z) && !shift)
		{
			if (!undo_.empty())
			{
				redo_.push_back(Snap());
				Snapshot s = undo_.back();
				undo_.pop_back();
				Restore(s);
			}
		}
		else if (ctrl && !readOnly_ && (input.Pressed(K::Y) || (input.Pressed(K::Z) && shift)))
		{
			if (!redo_.empty())
			{
				undo_.push_back(Snap());
				Snapshot s = redo_.back();
				redo_.pop_back();
				Restore(s);
			}
		}

		if (!readOnly_)
		{
			if (input.Pressed(K::Backspace))
			{
				if (!hasSel)
				{
					anchor_ = ctrl ? PrevWord(caret_) : (caret_ > 0 ? caret_ - 1 : 0);
				}
				ReplaceSelection("", 2);
			}
			if (input.Pressed(K::Delete))
			{
				if (!hasSel)
				{
					anchor_ = caret_;
					caret_ = ctrl ? NextWord(caret_) : std::min(caret_ + 1, value_.size());
				}
				ReplaceSelection("", 2);
			}
		}

		if (input.Pressed(K::Enter))
		{
			Commit();
		}
	}
};