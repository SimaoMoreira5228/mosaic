import MosaicCore.Proofs.ScalarAssign

namespace MosaicCore

theorem SInv.writeInt {σ : AState} {L : List Var} {c : Config} (h : SInv σ L c)
    {x : Var} {a : Addr} {i : VarInfo} (hx : σ.lookup x = some i)
    (ha : c.env.lookup x = some a) (ht : i.ty = Ty.int) (k : Int) :
    SInv σ L (c.withMem (c.mem.set a (some (Val.int k)))) := by
  refine ⟨h.keys, h.nodup, h.addrs, ?_, ?_, ?_, ?_⟩
  · intro y j b hj hb
    obtain ⟨hav, hv⟩ := h.vals y j b hj hb
    refine ⟨hav, ?_⟩
    by_cases hba : b = a
    · have hyx : y = x := h.injective y x b hb (by simpa [hba] using ha)
      subst hyx
      rw [hx] at hj
      cases hj
      exact Or.inl ⟨ht, k, by simp [Config.withMem, hba]⟩
    · rcases hv with ⟨hj, n, hn⟩ | ⟨m, r, hj, hr⟩
      · exact Or.inl ⟨hj, n, by simpa [Config.withMem, hba] using hn⟩
      · exact Or.inr ⟨m, r, hj, by simpa [Config.withMem, hba] using hr⟩
  · intro y hy b v hb hv
    by_cases hba : b = a
    · simp [Config.withMem, hba] at hv
      subst v
      intro ref href
      simp [Val.refs] at href
    · have hv' : c.mem b = some v := by simpa [Config.withMem, hba] using hv
      exact h.cover y hy b v hb hv'
  · intro b
    by_cases hba : b = a
    · subst b
      have hm : a ∈ c.env.map Prod.snd :=
        List.mem_map.mpr ⟨(x, a), lookup_mem_pairs _ _ _ ha, rfl⟩
      simp [Config.withMem, hm]
    · simpa [Config.withMem, hba] using h.cells b
  · intro b hb
    have hba : b ≠ a := by
      intro eq
      subst b
      have hm := (h.cells a).mpr
        (List.mem_map.mpr ⟨(x, a), lookup_mem_pairs _ _ _ ha, rfl⟩)
      rw [h.fresh a hb] at hm
      simp at hm
    simpa [Config.withMem, hba] using h.fresh b hb

theorem assign_deref_full {sigs : List Sig} {σ σ' : AState} {live : List Var}
    {x : Var} {value : Expr}
    (h : checkAssign sigs σ live (.deref (.var x)) value = .ok σ') :
    ∃ t info, checkExpr sigs σ (x :: live) [] value = .ok t ∧
      analyze t.state (.deref (.var x)) = .ok info ∧ info.ty = t.ty ∧
      info.writable = true ∧
      loansConflict t.state live t.loans Mode.exclusive info.locs
        (if info.direct then none else some info.root) = false ∧
      (info.direct = false → σ' = t.state) := by
  unfold checkAssign at h
  simp only [Except.bind_eq_ok'] at h
  obtain ⟨t, ht, info, ha, h⟩ := h
  cases hl : t.state.lookup info.root with
  | none =>
    simp [hl, throw, throwThe, MonadExceptOf.throw] at h
  | some current =>
    simp only [hl, Except.bind_eq_ok', require_ok, requireFree_ok, requireAvail_ok] at h
    obtain ⟨_, hty, _, hw, _, hf, _, _, _, _, hresult⟩ := h
    refine ⟨t, info, ht, ha, by simpa using hty, hw, by simpa using hf, ?_⟩
    intro hd
    simp [hd, pure_ok] at hresult
    exact hresult.symm

theorem run_assign_deref_s (sigs : List Sig) (σ σ' : AState) (live : List Var) (x : Var)
    (value : Expr) (hsc : value.scalar = true)
    (h : checkAssign sigs σ live (.deref (.var x)) value = .ok σ') :
    SRun sigs σ σ' live (.assign (.deref (.var x)) value) := by
  intro c rest hI hres hrest
  obtain ⟨t, info, ht, ha, hty, hw, hfree, hresult⟩ := assign_deref_full h
  obtain ⟨hst, v, hev, hsv⟩ := scalar_eval sigs (c := c.withKs rest) (held := [])
    (live := x :: live) hres [x] value t hsc
    ((hI.withKs rest).mono (by
      intro y hy
      simp only [List.mem_append, List.mem_cons] at hy
      simp only [Stmt.vars, Place.root, List.mem_append, List.mem_cons]
      rcases hy with hy | hy | hy
      · exact Or.inl (Or.inr hy)
      · exact Or.inl (Or.inl hy)
      · exact Or.inr hy))
    (by
      intro y hy
      simp only [List.mem_append, List.mem_singleton] at hy
      rcases hy with hy | rfl
      · exact List.mem_cons_of_mem _ (hrest y hy)
      · exact List.mem_cons_self) ht
  rw [hst] at ha hfree hresult
  have hx : x ∈ (Stmt.assign (.deref (.var x)) value).vars ++ live := by
    simp [Stmt.vars, Place.root]
  obtain ⟨hroot, hdir, hity, i, m, tr, ar, z, j, old, hi, hmty, hea, hmem, hcov, hp,
    hz, hj, hjt, hold, hlocs, _⟩ := deref_setup hI hx ha
  have hσ : σ' = σ := hresult hdir
  subst σ'
  have hv : ∃ k, v = Val.int k := by
    rcases hsv with ⟨_, k, hk⟩ | ⟨mode, r, hr, _, _⟩
    · exact ⟨k, hk⟩
    · have hbad : mode.refTy = Ty.int := hr.symm.trans (hty.symm.trans hity)
      cases mode <;> cases hbad
  obtain ⟨k, rfl⟩ := hv
  have hIl : SInv σ live c := hI.mono fun y hy => List.mem_append.mpr (Or.inr hy)
  rw [hdir, hroot, hlocs] at hfree
  have hIlRest := hIl.withKs rest
  have hacc := access_deref hIlRest.injective hIlRest.cover (by simp [hres]) hi hmty hea hmem hcov
    Mode.exclusive [] t.loans (by intro y hy; exact hrest y (by simpa using hy))
    (by simpa using hfree)
  have hwrite : c.mem.write tr (Val.int k) = some (c.mem.set tr.addr (some (Val.int k))) := by
    simp [Mem.write, hp, hold, Val.setAt]
  have s1 : step sigs (c.withKs (Task.run (.assign (.deref (.var x)) value) :: rest)) =
      some (c.withKs (Task.dropVal (Val.int old) :: Task.storeVal tr (Val.int k) :: rest)) := by
    change (evalExpr sigs (c.withKs rest) [x] [] value).bind _ = _
    rw [hev]
    simp only [Config.withKs] at hacc
    simp [hacc, Mem.read, hp, hold, Val.getAt, Config.withKs, Config.withMN, Val.refs]
  have s2 := step_dropVal_plain (sigs := sigs) c (Task.storeVal tr (Val.int k) :: rest)
    (Val.int old) (by simp) (by simp) (by simp) (by simp)
  have s3 := step_storeVal (sigs := sigs) c rest tr (Val.int k) _ hwrite
  refine ⟨c.withMem (c.mem.set tr.addr (some (Val.int k))),
    Reaches.step s1 (Reaches.step s2 (Reaches.step s3 (Reaches.refl _))), ?_, rfl, hres, rfl⟩
  exact hIl.writeInt hj hz hjt k

end MosaicCore
