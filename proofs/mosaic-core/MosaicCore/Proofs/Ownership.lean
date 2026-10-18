import MosaicCore.Proofs.Count

namespace MosaicCore

inductive Owns (m : Mem) : Ty → Val → Cnt → Prop
  | unit : Owns m .unit .unit 0
  | int (k : Int) : Owns m .int (.int k) 0
  | lin (a : Addr) : m a = some .unit → Owns m .lin (.res a) (Cnt.one a)
  | box (a : Addr) (t : Ty) (w : Val) (n total : Cnt) :
      m a = some w → Owns m t w n → total = Cnt.one a + n → Owns m (.box t) (.box a) total
  | pair (l r : Ty) (v1 v2 : Val) (n1 n2 total : Cnt) :
      Owns m l v1 n1 → Owns m r v2 n2 → total = n1 + n2 → Owns m (.pair l r) (.pair v1 v2) total
  | enumLeft (l r : Ty) (v : Val) (n : Cnt) :
      Owns m l v n → Owns m (.enum l r) (.variant false v) n
  | enumRight (l r : Ty) (v : Val) (n : Cnt) :
      Owns m r v n → Owns m (.enum l r) (.variant true v) n

namespace Owns

theorem whole {m : Mem} {t : Ty} {v : Val} {n : Cnt} (h : Owns m t v n) : v.whole = true := by
  induction h with
  | unit => rfl
  | int => rfl
  | lin => rfl
  | box => rfl
  | pair l r v1 v2 n1 n2 total _ _ _ ih1 ih2 => simp [Val.whole, ih1, ih2]
  | enumLeft _ _ _ _ _ ih => simp [Val.whole, ih]
  | enumRight _ _ _ _ _ ih => simp [Val.whole, ih]

theorem refs {m : Mem} {t : Ty} {v : Val} {n : Cnt} (h : Owns m t v n) : v.refs = [] := by
  induction h with
  | unit => rfl
  | int => rfl
  | lin => rfl
  | box => rfl
  | pair l r v1 v2 n1 n2 total _ _ _ ih1 ih2 => simp [Val.refs, ih1, ih2]
  | enumLeft _ _ _ _ _ ih => simp [Val.refs, ih]
  | enumRight _ _ _ _ _ ih => simp [Val.refs, ih]

theorem live {m : Mem} {t : Ty} {v : Val} {n : Cnt} (h : Owns m t v n) :
    ∀ a, 0 < n a → (m a).isSome := by
  induction h with
  | unit => intro a ha; simp at ha
  | int => intro a ha; simp at ha
  | lin b hb =>
    intro a ha
    by_cases hab : a = b
    · subst hab; simp [hb]
    · simp [hab] at ha
  | box b t w n total hb _ htot ih =>
    intro a ha
    subst htot
    by_cases hab : a = b
    · subst hab; simp [hb]
    · exact ih a (by simpa [hab] using ha)
  | pair l r v1 v2 n1 n2 total _ _ htot ih1 ih2 =>
    intro a ha
    subst htot
    simp at ha
    rcases Nat.eq_zero_or_pos (n1 a) with h0 | h0
    · exact ih2 a (by omega)
    · exact ih1 a h0
  | enumLeft _ _ _ _ _ ih => exact ih
  | enumRight _ _ _ _ _ ih => exact ih

theorem frame {m m' : Mem} {t : Ty} {v : Val} {n : Cnt} (h : Owns m t v n)
    (hm : ∀ a, 0 < n a → m' a = m a) : Owns m' t v n := by
  induction h with
  | unit => exact Owns.unit
  | int k => exact Owns.int k
  | lin b hb =>
    apply Owns.lin
    rw [hm b (by simp), hb]
  | box b t w n total hb hin htot ih =>
    subst htot
    refine Owns.box b t w n _ ?_ (ih (fun a ha => hm a (by simp; omega))) rfl
    rw [hm b (by simp; omega), hb]
  | pair l r v1 v2 n1 n2 total h1 h2 htot ih1 ih2 =>
    subst htot
    exact Owns.pair l r v1 v2 n1 n2 _ (ih1 (fun a ha => hm a (by simp; omega)))
      (ih2 (fun a ha => hm a (by simp; omega))) rfl
  | enumLeft l r v n _ ih => exact Owns.enumLeft l r v n (ih hm)
  | enumRight l r v n _ ih => exact Owns.enumRight l r v n (ih hm)

theorem copy_zero {m : Mem} {t : Ty} {v : Val} {n : Cnt} (h : Owns m t v n)
    (hc : t.isCopy = true) : n = 0 := by
  induction h with
  | unit => rfl
  | int => rfl
  | lin => simp [Ty.isCopy] at hc
  | box => simp [Ty.isCopy] at hc
  | pair l r v1 v2 n1 n2 total _ _ htot ih1 ih2 =>
    subst htot
    simp [Ty.isCopy] at hc
    rw [ih1 hc.1, ih2 hc.2]
    exact Cnt.add_zero 0
  | enumLeft _ _ _ _ _ ih =>
    simp [Ty.isCopy] at hc
    exact ih hc.1
  | enumRight _ _ _ _ _ ih =>
    simp [Ty.isCopy] at hc
    exact ih hc.2

theorem int_value {m : Mem} {v : Val} {n : Cnt} (h : Owns m .int v n) : ∃ k, v = .int k := by
  cases h with
  | int k => exact ⟨k, rfl⟩

end Owns

end MosaicCore
