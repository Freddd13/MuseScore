// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "notevelocity.h"
#include "property.h"
#include <QSettings>
#include <QHash>

namespace Ms { namespace PasteVelocity {
enum Mode { KeepSound, KeepOffset, Reset };
inline const char* setting() { return "kumo/input/copyVelocity"; }
inline bool& enabled() { static bool on = false; return on; }
inline Mode policy()
      {
      return enabled() ? Mode(qBound(0, QSettings().value(setting(), 0).toInt(), 2)) : KeepOffset;
      }

// Capture at copy time. The source score can have changed or closed by paste time.
struct Value {
      Note::ValueType type = Note::ValueType::OFFSET_VAL;
      int raw = 0;
      int base = 0;
      static Value source(const Note* n)
            {
            return { n->veloType(), n->veloOffset(), NoteVelocity::referenceBase(n) };
            }
      void apply(Note* n, Mode mode, int previousBase = 0) const
            {
            if (!n)
                  return;
            auto output = type;
            int offset = raw;
            if (mode == Reset) {
                  output = Note::ValueType::OFFSET_VAL;
                  offset = 0;
                  }
            else if (mode == KeepSound && type == Note::ValueType::OFFSET_VAL && raw && base
                     && ((previousBase && previousBase != base) || base != NoteVelocity::referenceBase(n))) {
                  output = Note::ValueType::USER_VAL;
                  offset = NoteVelocity::effective(base, type, raw);
                  }
            if (n->veloType() != output)
                  n->undoChangeProperty(Pid::VELO_TYPE, int(output));
            if (n->veloOffset() != offset)
                  n->undoChangeProperty(Pid::VELO_OFFSET, offset);
            }
      };

// A reader may create a detached Note before its destination chord exists.
// Only keep clipboard references for the duration of this paste, never in MSCZ.
class ReadScope {
      static ReadScope*& current() { static thread_local ReadScope* active = nullptr; return active; }
      ReadScope* previous;
      QHash<const Note*, int> bases;
public:
      const Mode mode = policy();
      ReadScope() : previous(current()) { current() = this; }
      ~ReadScope() { current() = previous; }
      ReadScope(const ReadScope&) = delete;
      ReadScope& operator=(const ReadScope&) = delete;
      static void remember(const Note* n, int base)
            {
            if (current() && base >= 1 && base <= 127)
                  current()->bases.insert(n, base);
            }
      Value read(const Note* n) const { return {n->veloType(), n->veloOffset(), bases.value(n)}; }
      bool needsConversion() const { return mode != KeepOffset && !bases.isEmpty(); }
      void finish(Note* n, int previousBase = 0) const
            {
            if (bases.contains(n))
                  read(n).apply(n, mode, previousBase);
            }
      };
} }
