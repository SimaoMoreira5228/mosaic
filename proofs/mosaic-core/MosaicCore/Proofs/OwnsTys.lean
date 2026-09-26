import MosaicCore.Proofs.Release

namespace MosaicCore

def OwnsTys (m : Mem) : List Ty → List Val → Cnt → Prop
  | [], [], n => n = 0
  | t :: ts, v :: vs, n => ∃ n1 n2, Owns m t v n1 ∧ OwnsTys m ts vs n2 ∧ n = n1 + n2
  | _, _, _ => False

theorem OwnsTys.length_eq {m : Mem} :
    ∀ {ts : List Ty} {vs : List Val} {n : Cnt}, OwnsTys m ts vs n → vs.length = ts.length
  | [], [], n, _ => rfl
  | t :: ts, v :: vs, n, h => by
    obtain ⟨n1, n2, _, h2, _⟩ := h
    simp [OwnsTys.length_eq h2]
  | [], _ :: _, n, h => h.elim
  | _ :: _, [], n, h => h.elim

theorem OwnsTys.frame {m m' : Mem} :
    ∀ {ts : List Ty} {vs : List Val} {n : Cnt}, OwnsTys m ts vs n →
      (∀ b, 0 < n b → m' b = m b) → OwnsTys m' ts vs n
  | [], [], n, h, _ => h
  | t :: ts, v :: vs, n, h, hm => by
    obtain ⟨n1, n2, h1, h2, hsum⟩ := h
    subst hsum
    exact ⟨n1, n2, Owns.frame h1 (fun b hb => hm b (by simp; omega)),
      OwnsTys.frame h2 (fun b hb => hm b (by simp; omega)), rfl⟩
  | [], _ :: _, n, h, _ => h.elim
  | _ :: _, [], n, h, _ => h.elim

theorem OwnsTys.toList {m : Mem} :
    ∀ {ts : List Ty} {vs : List Val} {n : Cnt}, OwnsTys m ts vs n → OwnsList m vs n
  | [], [], n, h => h
  | t :: ts, v :: vs, n, h => by
    obtain ⟨n1, n2, h1, h2, hsum⟩ := h
    exact Or.inl ⟨t, n1, n2, h1, OwnsTys.toList h2, hsum⟩
  | [], _ :: _, n, h => h.elim
  | _ :: _, [], n, h => h.elim

theorem OwnsList.append {m : Mem} :
    ∀ {xs ys : List Val} {n1 n2 : Cnt}, OwnsList m xs n1 → OwnsList m ys n2 →
      OwnsList m (xs ++ ys) (n1 + n2)
  | [], ys, n1, n2, h1, h2 => by
    simp only [OwnsList] at h1
    subst h1
    simpa [Cnt.zero_add] using h2
  | x :: xs, ys, n1, n2, h1, h2 => by
    rcases h1 with ⟨t, a, b, hx, hxs, hsum⟩ | ⟨hx, hxs⟩
    · subst hsum
      refine Or.inl ⟨t, a, b + n2, hx, OwnsList.append hxs h2, ?_⟩
      exact Cnt.ext fun y => by simp <;> omega
    · exact Or.inr ⟨hx, OwnsList.append hxs h2⟩

theorem OwnsTys.view {m : Mem} :
    ∀ {ts : List Ty} {vs : List Val} {n : Cnt} (i : Nat) {t : Ty},
      OwnsTys m ts vs n → ts[i]? = some t →
      ∃ v nv rest, vs[i]? = some v ∧ Owns m t v nv ∧ OwnsList m (vs.eraseIdx i) rest ∧
        n = nv + rest
  | [], [], n, i, t, h, hi => by simp at hi
  | t0 :: ts, v0 :: vs, n, 0, t, h, hi => by
    obtain ⟨n1, n2, h1, h2, hsum⟩ := h
    simp at hi
    subst hi
    exact ⟨v0, n1, n2, rfl, h1, OwnsTys.toList h2, hsum⟩
  | t0 :: ts, v0 :: vs, n, i + 1, t, h, hi => by
    obtain ⟨n1, n2, h1, h2, hsum⟩ := h
    simp at hi
    obtain ⟨v, nv, rest, hv, hown, hrest, hn⟩ := OwnsTys.view i h2 hi
    refine ⟨v, nv, n1 + rest, by simpa using hv, hown, ?_, ?_⟩
    · exact Or.inl ⟨t0, n1, rest, h1, hrest, rfl⟩
    · subst hsum hn
      exact Cnt.ext fun y => by simp <;> omega
  | [], _ :: _, n, i, t, h, hi => h.elim
  | _ :: _, [], n, i, t, h, hi => h.elim

end MosaicCore
