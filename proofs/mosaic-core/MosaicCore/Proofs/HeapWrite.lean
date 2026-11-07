import MosaicCore.Proofs.HeapPop

namespace MosaicCore

def AState.rebind (σ : AState) (x : Var) (loans : List Loan) : AState :=
  σ.update x fun j => { j with init := Init.avail, loans := loans }

theorem rebind_lookup (σ : AState) (x : Var) (loans : List Loan) (y : Var) :
    (σ.rebind x loans).lookup y =
      (σ.lookup y).map fun j => if y = x then { j with init := Init.avail, loans := loans } else j := by
  unfold AState.rebind
  exact update_lookup σ x _ y

theorem rebind_ty {σ : AState} {x : Var} {loans : List Loan} {y : Var} {j : VarInfo}
    (h : (σ.rebind x loans).lookup y = some j) :
    ∃ j0, σ.lookup y = some j0 ∧ j0.ty = j.ty ∧ (y ≠ x → j = j0) := by
  rw [rebind_lookup] at h
  obtain ⟨j0, hj0, hjj⟩ := Option.map_eq_some_iff.mp h
  by_cases hy : y = x
  · simp only [hy, ite_true] at hjj
    subst hjj
    exact ⟨j0, hj0, rfl, fun e => absurd hy e⟩
  · simp only [hy, ite_false] at hjj
    subst hjj
    exact ⟨j0, hj0, rfl, fun _ => rfl⟩

theorem rebind_keys (σ : AState) (x : Var) (loans : List Loan) :
    (σ.rebind x loans).map Prod.fst = σ.map Prod.fst :=
  update_keys σ x _

theorem HInv.assignRef {σ : AState} {L : List Var} {c c' : Config} (h : HInv σ L c) {x : Var}
    {a : Addr} {i : VarInfo} {T : Ty} {md : Mode} (hx : σ.lookup x = some i)
    (hl : c.env.lookup x = some a) (hty : i.ty.refTarget = some (md, T)) (r : Ref)
    (loans : List Loan) (hmem : c'.mem = c.mem.set a (some (md.handle r))) (henv : c'.env = c.env)
    (hnext : c'.next = c.next)
    (hcover : CoverAt c' (σ.rebind x loans) T [(md, r)] loans) :
    HInv (σ.rebind x loans) L c' := by
  obtain ⟨cnt, hv, hle, hd, hcells⟩ := h.owned
  have hcx := hv x i a hx hl
  have hxk : x ∈ σ.map Prod.fst := by rw [h.keys]; exact key_of_lookup _ _ _ hl
  have hroot := hcx.root
  have hmeq : ∀ b, 0 < cnt x b → ∀ y, y ≠ x → y ∈ σ.map Prod.fst → cnt y b = 0 := by
    intro b hb y hy hyk
    rcases hd y x b hy hyk hxk with h1 | h1
    · exact h1
    · omega
  have hnota : ∀ y, y ≠ x → y ∈ σ.map Prod.fst → ∀ b, 0 < cnt y b → b ≠ a := by
    intro y hy hyk b hb e
    subst e
    have := hmeq b hroot y hy hyk
    omega
  refine ⟨by rw [rebind_keys, henv]; exact h.keys, by rw [rebind_keys]; exact h.nodup, ?_,
    ⟨cnt, ?_, hle, ?_, ?_⟩, ?_⟩
  · intro b hb
    rw [hmem]
    have hb' := h.fresh b (by rw [← hnext]; exact hb)
    have hba : b ≠ a := by
      intro e
      subst e
      have := hcx.live b hroot
      rw [hb'] at this
      simp at this
    simp [hba, hb']
  · intro y j b hj he
    rw [henv] at he
    obtain ⟨j0, hj0, hty0, hne⟩ := rebind_ty hj
    have hc := hv y j0 b hj0 he
    by_cases hyx : y = x
    · subst hyx
      rw [hl] at he
      cases he
      rw [hx] at hj0
      cases hj0
      obtain ⟨w, nin, hw, hvo, hn⟩ := hc
      unfold ValOwn at hvo
      rw [hty] at hvo
      refine ⟨md.handle r, 0, by simp [hmem], ?_, ?_⟩
      · unfold ValOwn
        rw [← hty0, hty]
        exact ⟨⟨r, rfl⟩, rfl⟩
      · rw [hn, hvo.2]
    · have hyk : y ∈ σ.map Prod.fst := key_of_lookup _ _ _ hj0
      rw [← hty0]
      refine hc.frame fun b' hb' => ?_
      rw [hmem]
      simp [Mem.set_apply, hnota y hyx hyk b' hb']
  · intro y z b hyz hy hz
    rw [rebind_keys] at hy hz
    exact hd y z b hyz hy hz
  · intro b
    rw [hmem, rebind_keys]
    have hs := hcx.live a hroot
    by_cases hba : b = a
    · subst hba
      constructor
      · intro _
        exact ⟨x, hxk, hroot⟩
      · intro _
        simp
    · simpa [Mem.set_apply, hba] using hcells b
  · intro y hy j b T' md' r' hj he hr hm
    rw [henv] at he
    obtain ⟨j0, hj0, hty0, hne⟩ := rebind_ty hj
    by_cases hyx : y = x
    · subst hyx
      rw [hl] at he
      cases he
      rw [hx] at hj0
      cases hj0
      rw [← hty0, hty] at hr
      have hrr := Option.some.inj hr
      simp only [Prod.mk.injEq] at hrr
      obtain ⟨rfl, rfl⟩ := hrr
      have hm' : c'.mem a = some (md.handle r) := by simp [hmem]
      rw [hm'] at hm
      have hr' : r = r' := by
        cases md <;> simp [Mode.handle] at hm <;> simp [hm]
      subst hr'
      have hloans : (σ.rebind y loans).lookup y = some { i with init := Init.avail, loans := loans } := by
        simp [rebind_lookup, hx]
      rw [hloans] at hj
      cases hj
      exact hcover
    · have hj' : j = j0 := hne hyx
      subst hj'
      have hyk : y ∈ σ.map Prod.fst := key_of_lookup _ _ _ hj0
      have hmo : c.mem b = some (md'.handle r') := by
        rw [hmem] at hm
        have hba : b ≠ a := by
          have hc := hv y j b hj0 he
          exact hnota y hyx hyk b hc.root
        simpa [Mem.set_apply, hba] using hm
      have hc := h.cover y hy j b T' md' r' hj0 he hr hmo
      intro hh hhm
      obtain ⟨l, hl', hmd, z, k, hz, hze, hzk, hjt⟩ := hc hh hhm
      have hk' : ∃ k', (σ.rebind x loans).lookup z = some k' := by
        apply lookup_some_of_key
        rw [rebind_keys]
        exact key_of_lookup _ _ _ hzk
      obtain ⟨k', hk'⟩ := hk'
      obtain ⟨k0, hk0, hty1, _⟩ := rebind_ty hk'
      rw [hzk] at hk0
      cases hk0
      exact ⟨l, hl', hmd, z, k', hz, by rw [henv]; exact hze, hk', by rw [← hty1]; exact hjt⟩

theorem HInv.replace {σ : AState} {L : List Var} {c : Config} (h : HInv σ L c) {x : Var}
    {a : Addr} {i : VarInfo} (hx : σ.lookup x = some i) (hl : c.env.lookup x = some a)
    (hty : i.ty.refTarget = none) (m1 : Mem)
    (hdom : ∀ b, (m1 b).isSome = (c.mem b).isSome)
    (hown : ∀ n, CellOwn c.mem i.ty a n →
      CellOwn m1 i.ty a n ∧ ∀ b, n b = 0 → m1 b = c.mem b) :
    HInv σ L (c.withMem m1) := by
  obtain ⟨cnt, hv, hle, hd, hcells⟩ := h.owned
  have hcx := hv x i a hx hl
  obtain ⟨hcx', hsame⟩ := hown _ hcx
  have hxk : x ∈ σ.map Prod.fst := by rw [h.keys]; exact key_of_lookup _ _ _ hl
  have hout : ∀ y b, y ≠ x → y ∈ σ.map Prod.fst → 0 < cnt y b → m1 b = c.mem b := by
    intro y b hy hyk hb
    apply hsame
    rcases hd y x b hy hyk hxk with h1 | h1
    · omega
    · exact h1
  refine ⟨h.keys, h.nodup, ?_, ⟨cnt, ?_, hle, hd, ?_⟩, ?_⟩
  · intro b hb
    have h1 := hdom b
    rw [h.fresh b hb] at h1
    simpa using h1
  · intro y j b hj he
    by_cases hyx : y = x
    · subst hyx
      rw [hx] at hj
      cases hj
      have he' : c.env.lookup y = some b := he
      rw [hl] at he'
      cases he'
      exact hcx'
    · exact (hv y j b hj he).frame fun b' hb' => hout y b' hyx (key_of_lookup _ _ _ hj) hb'
  · intro b
    simp only [Config.withMem_mem]
    rw [hdom b]
    exact hcells b
  · intro y hy j b T md r hj he hr hm
    by_cases hyx : y = x
    · subst hyx
      rw [hx] at hj
      cases hj
      rw [hty] at hr
      cases hr
    · have hmo : c.mem b = some (md.handle r) := by
        have hc := hv y j b hj he
        have := hout y b hyx (key_of_lookup _ _ _ hj) hc.root
        simpa [this] using hm
      exact h.cover y hy j b T md r hj he hr hmo

end MosaicCore
