import MosaicCore.Proofs.ScalarExpr

namespace MosaicCore

theorem Cover.of_env {c c' : Config} {H : List (Mode × Ref)} {loans : List Loan}
    (h : Cover c H loans) (he : ∀ z b, c.env.lookup z = some b → c'.env.lookup z = some b) :
    Cover c' H loans := by
  intro hh hhm
  obtain ⟨l, hl, hm, z, hz, hlk⟩ := h hh hhm
  exact ⟨l, hl, hm, z, hz, he z _ hlk⟩

theorem Cover.mono {c : Config} {H : List (Mode × Ref)} {loans loans' : List Loan}
    (h : Cover c H loans) (hs : ∀ l ∈ loans, l ∈ loans') : Cover c H loans' := by
  intro hh hhm
  obtain ⟨l, hl, hrest⟩ := h hh hhm
  exact ⟨l, hs l hl, hrest⟩

theorem lookup_cons_ne {α β : Type} [BEq α] [LawfulBEq α] (x z : α) (b : β) (l : List (α × β))
    (h : z ≠ x) : ((x, b) :: l).lookup z = l.lookup z := by
  have hb : (z == x) = false := beq_false_of_ne h
  simp [List.lookup, hb]

theorem SInv.keys_fresh {σ : AState} {L : List Var} {c : Config} (h : SInv σ L c) {x : Var}
    (hx : x ∉ σ.map Prod.fst) : x ∉ c.env.map Prod.fst := by
  rw [← h.keys]
  exact hx

theorem SInv.add_fresh {σ : AState} {L : List Var} {c : Config} (h : SInv σ L c)
    {x : Var} (hx : x ∉ σ.map Prod.fst) : SInv σ (x :: L) c := by
  refine { h with cover := ?_ }
  intro y hy a v hl hv
  simp only [List.mem_cons] at hy
  rcases hy with rfl | hy
  · have hxe := h.keys_fresh hx
    exact False.elim (hxe (key_of_lookup _ _ _ hl))
  · exact h.cover y hy a v hl hv

theorem SInv.next_fresh {σ : AState} {L : List Var} {c : Config} (h : SInv σ L c) :
    c.next ∉ c.env.map Prod.snd := by
  intro hm
  have := (h.cells c.next).mpr hm
  rw [h.fresh c.next (Nat.le_refl _)] at this
  simp at this

theorem SInv.push {σ : AState} {L L' : List Var} {c c1 : Config} (h : SInv σ L c) {x : Var}
    (hx : x ∉ σ.map Prod.fst) {v : Val} (entry : VarInfo) (hinit : entry.init = Init.avail)
    (hmem : c1.mem = c.mem.set c.next (some v)) (hnext : c1.next = c.next + 1)
    (henv : c1.env = (x, c.next) :: c.env)
    (hkind : (entry.ty = Ty.int ∧ ∃ k, v = Val.int k) ∨
      (∃ (m : Mode) (r : Ref), entry.ty = m.refTy ∧ v = m.handle r ∧
        CoverT c1 ((x, entry) :: σ) [(m, r)] entry.loans))
    (hL : ∀ y ∈ L', y = x ∨ y ∈ L) : SInv ((x, entry) :: σ) L' c1 := by
  have hxe : x ∉ c.env.map Prod.fst := h.keys_fresh hx
  have hold : ∀ y a, c.env.lookup y = some a → c1.env.lookup y = some a ∧ a ≠ c.next := by
    intro y a hl
    have hy : y ≠ x := fun e => hxe (e ▸ key_of_lookup _ _ _ hl)
    refine ⟨by rw [henv, lookup_cons_ne x y _ _ hy]; exact hl, fun e => ?_⟩
    exact h.next_fresh (e ▸ List.mem_map.mpr ⟨(y, a), lookup_mem_pairs _ _ _ hl, rfl⟩)
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
  · simp [henv, h.keys]
  · simp only [List.map_cons, List.nodup_cons]
    exact ⟨hx, h.nodup⟩
  · rw [henv]
    simp only [List.map_cons, List.nodup_cons]
    exact ⟨h.next_fresh, h.addrs⟩
  · intro y i a hy hl
    by_cases hyx : y = x
    · subst hyx
      rw [henv] at hl
      simp [List.lookup] at hy hl
      subst hy hl
      refine ⟨hinit, ?_⟩
      rcases hkind with ⟨ht, k, rfl⟩ | ⟨m, r, ht, rfl, _⟩
      · exact Or.inl ⟨ht, k, by simp [hmem]⟩
      · exact Or.inr ⟨m, r, ht, by simp [hmem]⟩
    · rw [lookup_cons_ne x y _ _ hyx] at hy
      rw [henv, lookup_cons_ne x y _ _ hyx] at hl
      obtain ⟨hi, hk⟩ := h.vals y i a hy hl
      have hne := (hold y a hl).2
      refine ⟨hi, ?_⟩
      rcases hk with ⟨ht, k, hk⟩ | ⟨m, r, ht, hk⟩
      · exact Or.inl ⟨ht, k, by simpa [hmem, hne] using hk⟩
      · exact Or.inr ⟨m, r, ht, by simpa [hmem, hne] using hk⟩
  · intro y hy a w hl hw
    by_cases hyx : y = x
    · subst hyx
      rw [henv] at hl
      simp [List.lookup] at hl
      subst hl
      rw [hmem] at hw
      simp at hw
      subst hw
      rcases hkind with ⟨ht, k, rfl⟩ | ⟨m, r, ht, rfl, hc⟩
      · exact fun hh hhm => by simp [Val.refs] at hhm
      · cases m <;> simpa [AState.loansOf, List.lookup, Val.refs, Mode.handle] using hc
    · have hyL : y ∈ L := (hL y hy).resolve_left hyx
      rw [henv, lookup_cons_ne x y _ _ hyx] at hl
      have hne := (hold y a hl).2
      rw [hmem] at hw
      simp only [Mem.set_apply, hne, ite_false] at hw
      have hc := h.cover y hyL a w hl hw
      rw [show AState.loansOf ((x, entry) :: σ) y = σ.loansOf y by
        simp [AState.loansOf, lookup_cons_ne x y _ _ hyx]]
      apply hc.of_lookup (fun z b hz => (hold z b hz).1)
      intro z j hz
      have hzx : z ≠ x := fun e => hx (e ▸ key_of_lookup _ _ _ hz)
      rw [lookup_cons_ne x z _ _ hzx]
      exact hz
  · intro b
    rw [henv, hmem]
    by_cases hb : b = c.next
    · subst hb; simp
    · simp [hb, h.cells b]
  · intro b hb
    rw [hmem]
    have : b ≠ c.next := by omega
    simp [this, h.fresh b (by omega)]

theorem SInv.pop {σ0 : AState} {i : VarInfo} {x : Var} {a : Addr} {env0 : List (Var × Addr)}
    {L : List Var} {c c' : Config} (h : SInv ((x, i) :: σ0) L c) (henv : c.env = (x, a) :: env0)
    (hmem : c'.mem = c.mem.set a none) (henv' : c'.env = env0) (hnext : c'.next = c.next)
    (hguard : ∀ y ∈ L, ∀ l ∈ σ0.loansOf y, l.loc.root ≠ Root.frame x) : SInv σ0 L c' := by
  have hkeys := h.keys
  rw [henv] at hkeys
  simp only [List.map_cons, List.cons.injEq, true_and] at hkeys
  have hnd := h.nodup
  simp only [List.map_cons, List.nodup_cons] at hnd
  have had := h.addrs
  rw [henv] at had
  simp only [List.map_cons, List.nodup_cons] at had
  have hxe : x ∉ env0.map Prod.fst := by rw [← hkeys]; exact hnd.1
  have hb : ∀ y b, env0.lookup y = some b → y ≠ x ∧ b ≠ a ∧ c.env.lookup y = some b := by
    intro y b hl
    have hy : y ≠ x := fun e => hxe (e ▸ key_of_lookup _ _ _ hl)
    refine ⟨hy, fun e => had.1 (e ▸ List.mem_map.mpr ⟨(y, b), lookup_mem_pairs _ _ _ hl, rfl⟩), ?_⟩
    rw [henv, lookup_cons_ne x y _ _ hy]
    exact hl
  refine ⟨by rw [henv', hkeys], hnd.2, by rw [henv']; exact had.2, ?_, ?_, ?_, ?_⟩
  · intro y j b hy hl
    rw [henv'] at hl
    obtain ⟨hyx, hba, hl'⟩ := hb y b hl
    have hy' : ((x, i) :: σ0).lookup y = some j := by rw [lookup_cons_ne x y _ _ hyx]; exact hy
    obtain ⟨hi, hk⟩ := h.vals y j b hy' hl'
    refine ⟨hi, ?_⟩
    rw [hmem]
    simp only [Mem.set_apply, hba, ite_false]
    exact hk
  · intro y hy b w hl hw
    rw [henv'] at hl
    obtain ⟨hyx, hba, hl'⟩ := hb y b hl
    rw [hmem] at hw
    simp only [Mem.set_apply, hba, ite_false] at hw
    have hc := h.cover y hy b w hl' hw
    rw [show AState.loansOf ((x, i) :: σ0) y = σ0.loansOf y by
      simp [AState.loansOf, lookup_cons_ne x y _ _ hyx]] at hc
    intro hh hhm
    obtain ⟨hp, l, hl2, hm, z, j, hz, hlk, hj, hjt⟩ := hc hh hhm
    have hzx : z ≠ x := fun e => hguard y hy l hl2 (by rw [hz, e])
    refine ⟨hp, l, hl2, hm, z, j, hz, ?_, ?_, hjt⟩
    · rw [henv', ← lookup_cons_ne x z a env0 hzx, ← henv]
      exact hlk
    · rw [lookup_cons_ne x z i σ0 hzx] at hj
      exact hj
  · intro b
    rw [hmem, henv']
    by_cases hba : b = a
    · subst hba; simp [had.1]
    · simp only [Mem.set_apply, hba, ite_false]
      rw [h.cells b, henv]
      simp [hba]
  · intro b hb'
    rw [hmem]
    by_cases hba : b = a
    · subst hba; simp
    · simp only [Mem.set_apply, hba, ite_false]
      exact h.fresh b (by omega)

theorem update_keys (σ : AState) (x : Var) (f : VarInfo → VarInfo) :
    (σ.update x f).map Prod.fst = σ.map Prod.fst := by
  induction σ with
  | nil => rfl
  | cons e rest ih =>
    obtain ⟨y, i⟩ := e
    simp only [AState.update, List.map_cons] at ih ⊢
    by_cases hyx : y = x <;> simp [hyx, ih]

theorem update_lookup (σ : AState) (x : Var) (f : VarInfo → VarInfo) (y : Var) :
    (σ.update x f).lookup y = (σ.lookup y).map fun j => if y = x then f j else j := by
  induction σ with
  | nil => rfl
  | cons e rest ih =>
    obtain ⟨z, i⟩ := e
    simp only [AState.update, List.map_cons, List.lookup] at ih ⊢
    by_cases hyz : y = z
    · subst hyz
      by_cases hyx : y = x <;> simp [hyx]
    · have hb : (y == z) = false := beq_false_of_ne hyz
      by_cases hzx : z = x
      · subst hzx
        have hb' : (y == z) = false := hb
        simp [hb', ih]
      · simp [hb, hzx, ih]

theorem SInv.assign {σ : AState} {L : List Var} {c c' : Config} (h : SInv σ L c) {x : Var}
    {a : Addr} {i : VarInfo} (hx : σ.lookup x = some i) (hl : c.env.lookup x = some a)
    {w : Val} (loans' : List Loan) (hmem : c'.mem = c.mem.set a (some w)) (henv : c'.env = c.env)
    (hnext : c'.next = c.next)
    (hkind : (i.ty = Ty.int ∧ ∃ k, w = Val.int k) ∨
      (∃ (m : Mode) (r : Ref), i.ty = m.refTy ∧ w = m.handle r ∧
        CoverT c' (σ.update x fun j => { j with init := Init.avail, loans := loans' })
          [(m, r)] loans')) :
    SInv (σ.update x fun j => { j with init := Init.avail, loans := loans' }) L c' := by
  have hold : ∀ y b, c.env.lookup y = some b → y ≠ x → b ≠ a := by
    intro y b hy hyx e
    exact hyx (h.injective y x b hy (e ▸ hl))
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
  · rw [update_keys, henv]; exact h.keys
  · rw [update_keys]; exact h.nodup
  · rw [henv]; exact h.addrs
  · intro y j b hy hlk
    rw [henv] at hlk
    rw [update_lookup] at hy
    obtain ⟨j0, hj0, hjj⟩ := Option.map_eq_some_iff.mp hy
    by_cases hyx : y = x
    · subst hyx
      rw [hl] at hlk
      cases hlk
      simp only [ite_true] at hjj
      subst hjj
      rw [hx] at hj0
      cases hj0
      refine ⟨rfl, ?_⟩
      rcases hkind with ⟨ht, k, rfl⟩ | ⟨m, r, ht, rfl, _⟩
      · exact Or.inl ⟨ht, k, by simp [hmem]⟩
      · exact Or.inr ⟨m, r, ht, by simp [hmem]⟩
    · simp only [hyx, ite_false] at hjj
      subst hjj
      obtain ⟨hi, hk⟩ := h.vals y j0 b hj0 hlk
      have hne := hold y b hlk hyx
      refine ⟨hi, ?_⟩
      rcases hk with ⟨ht, k, hk⟩ | ⟨m, r, ht, hk⟩
      · exact Or.inl ⟨ht, k, by simpa [hmem, hne] using hk⟩
      · exact Or.inr ⟨m, r, ht, by simpa [hmem, hne] using hk⟩
  · intro y hy b v hlk hv
    rw [henv] at hlk
    by_cases hyx : y = x
    · subst hyx
      rw [hl] at hlk
      cases hlk
      rw [hmem] at hv
      simp at hv
      subst hv
      rw [show AState.loansOf (σ.update y fun j => { j with init := Init.avail, loans := loans' }) y
          = loans' by simp [AState.loansOf, update_lookup, hx]]
      rcases hkind with ⟨ht, k, rfl⟩ | ⟨m, r, ht, rfl, hc⟩
      · exact fun hh hhm => by simp [Val.refs] at hhm
      · cases m <;> simpa [Val.refs, Mode.handle] using hc
    · have hne := hold y b hlk hyx
      rw [hmem] at hv
      simp only [Mem.set_apply, hne, ite_false] at hv
      have hc := h.cover y hy b v hlk hv
      rw [show AState.loansOf (σ.update x fun j => { j with init := Init.avail, loans := loans' }) y
          = σ.loansOf y by simp [AState.loansOf, update_lookup, hyx]]
      apply hc.transport (fun z bb hz => by rw [henv]; exact hz)
      intro z j hz hjt
      rw [update_lookup, hz]
      by_cases hzx : z = x
      · subst hzx
        exact ⟨{ j with init := Init.avail, loans := loans' }, by simp, hjt⟩
      · exact ⟨j, by simp [hzx], hjt⟩
  · intro b
    rw [henv, hmem]
    by_cases hb : b = a
    · subst hb
      have hm : b ∈ c.env.map Prod.snd :=
        List.mem_map.mpr ⟨(x, b), lookup_mem_pairs _ _ _ hl, rfl⟩
      simp [hm]
    · simp [hb, h.cells b]
  · intro b hb
    rw [hmem]
    have hfr := h.fresh b (by omega)
    have : b ≠ a := by
      intro e
      subst e
      have := (h.cells b).mpr (List.mem_map.mpr ⟨(x, b), lookup_mem_pairs _ _ _ hl, rfl⟩)
      rw [hfr] at this
      simp at this
    simp [this, hfr]

end MosaicCore
