import MosaicCore.Proofs.ScalarExit

namespace MosaicCore

theorem assign_var_full {sigs : List Sig} {σ σ' : AState} {live : List Var} {x : Var}
    {value : Expr} (h : checkAssign sigs σ live (.var x) value = .ok σ') :
    ∃ t i, checkExpr sigs σ (x :: live) [] value = .ok t ∧ t.state.lookup x = some i ∧
      i.ty = t.ty ∧
      loansConflict t.state live t.loans Mode.exclusive [⟨Root.frame x, []⟩] none = false ∧
      σ' = t.state.update x
        (fun j => { j with init := Init.avail, loans := loansFor i.ty t.loans }) := by
  unfold checkAssign at h
  simp only [Except.bind_eq_ok'] at h
  obtain ⟨t, ht, info, ha, h⟩ := h
  simp only [analyze] at ha
  cases hl : t.state.lookup x with
  | none => simp [hl, throw, throwThe, MonadExceptOf.throw] at ha
  | some i =>
    simp only [hl, pure_ok] at ha
    subst ha
    simp only [hl, Except.bind_eq_ok', require_ok, requireFree_ok, pure_ok] at h
    obtain ⟨_, hty, _, _, _, hfree, _, _, hres⟩ := h
    exact ⟨t, i, ht, hl, by simpa using hty, by simpa using hfree, hres.symm⟩

theorem step_run_assign_var (sigs : List Sig) (c : Config) (rest : List Task) (x : Var)
    (value : Expr) :
    step sigs (c.withKs (Task.run (.assign (.var x) value) :: rest)) =
      (evalExpr sigs (c.withKs rest) [x] [] value).bind fun p =>
        (accessRef ((c.withMN p.mem p.next).withKs rest) [] p.value.refs Mode.exclusive
            (.var x)).bind fun r =>
          (p.mem.read r).bind fun old =>
            some (((c.withMN p.mem p.next).withKs rest).withKs
              (p.consumed.map Task.consumeVal ++
                (Task.dropVal old :: Task.storeVal r p.value :: rest))) := rfl

theorem run_assign_s (sigs : List Sig) (σ σ' : AState) (live : List Var) (x : Var)
    (value : Expr) (hsc : value.scalar = true)
    (h : checkAssign sigs σ live (.var x) value = .ok σ') :
    SRun sigs σ σ' live (.assign (.var x) value) := by
  intro c rest hI hres hrest
  obtain ⟨t, i, ht, hti, hity, hfree, rfl⟩ := assign_var_full h
  have hvars : ∀ y ∈ value.vars, y ∈ (Stmt.assign (.var x) value).vars ++ live := fun y hy => by
    simp [Stmt.vars, Place.root, hy]
  obtain ⟨hst, v, hev, hsv⟩ := scalar_eval sigs (c := c.withKs rest) (held := []) (live := x :: live)
    hres [x] value t hsc ((hI.withKs rest).mono (by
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
  rw [hst] at hti hfree
  obtain ⟨a, hea⟩ := hI.addr hti
  obtain ⟨_, hk⟩ := hI.vals x i a hti hea
  have hIl : SInv σ live c := hI.mono fun y hy => List.mem_append.mpr (Or.inr hy)
  have hc : Cover (c.withKs rest) v.refs t.loans := by
    rcases hsv with ⟨_, k, rfl⟩ | ⟨m, r, _, rfl, hc⟩
    · exact Cover.nil _ _
    · cases m <;> simpa [Val.refs, Mode.handle] using hc.toCover
  have hacc : accessRef (c.withKs rest) [] v.refs Mode.exclusive (.var x) = some ⟨a, []⟩ := by
    have := accessRef_flat_live (c := c.withKs rest) (σ := σ) (live := live) hIl.injective
      hIl.cover.toCover (by simp [hres]) hc (p := Place.var x) rfl hea Mode.exclusive []
      (fun y hy => hrest y (by simpa using hy)) (by simpa [Place.flatPath, Place.root] using hfree)
    simpa [Place.flatPath] using this
  have hold : ∃ old, c.mem a = some old ∧ (∀ l r, old ≠ Val.pair l r) ∧
      (∀ b, old ≠ Val.box b) ∧ (∀ t p, old ≠ Val.variant t p) ∧
      ∀ z, old ≠ Val.res z := by
    rcases hk with ⟨_, k, hk⟩ | ⟨m, r, _, hk⟩
    · exact ⟨_, hk, by simp, by simp, by simp, by simp⟩
    · cases m <;> exact ⟨_, hk, by simp [Mode.handle], by simp [Mode.handle],
        by simp [Mode.handle], by simp [Mode.handle]⟩
  obtain ⟨old, hold, hp1, hp2, hp3, hp4⟩ := hold
  have hm : c.mem.write ⟨a, []⟩ v = some (c.mem.set a (some v)) := by
    simp [Mem.write, hold, Val.setAt]
  have s1 : step sigs (c.withKs (Task.run (.assign (.var x) value) :: rest)) =
      some (c.withKs (Task.dropVal old :: Task.storeVal ⟨a, []⟩ v :: rest)) := by
    have hacc' := hacc
    simp only [Config.withKs] at hacc'
    rw [step_run_assign_var, hev]
    simp [hacc', Mem.read, hold, Val.getAt, Config.withKs, Config.withMN]
  have s2 := step_dropVal_plain (sigs := sigs) c (Task.storeVal ⟨a, []⟩ v :: rest) old hp1 hp2 hp3 hp4
  have s3 := step_storeVal (sigs := sigs) c rest ⟨a, []⟩ v _ hm
  refine ⟨c.withMem (c.mem.set a (some v)),
    Reaches.step s1 (Reaches.step s2 (Reaches.step s3 (Reaches.refl _))), ?_, rfl, hres, rfl⟩
  rw [hst]
  refine hIl.assign (σ := σ) (c' := c.withMem (c.mem.set a (some v))) hti hea (w := v) (loansFor i.ty t.loans) rfl rfl rfl ?_
  rcases hsv with ⟨ht', k, rfl⟩ | ⟨m, r, ht', rfl, hc'⟩
  · exact Or.inl ⟨by rw [hity]; exact ht', k, rfl⟩
  · refine Or.inr ⟨m, r, by rw [hity]; exact ht', rfl, ?_⟩
    have hl : loansFor i.ty t.loans = t.loans := by
      rw [hity, ht']; cases m <;> simp [loansFor, Ty.hasBorrow, Mode.refTy]
    rw [hl]
    apply hc'.transport (fun _ _ h => h)
    intro z j hz hjt
    rw [update_lookup, hz]
    by_cases hzx : z = x
    · subst hzx
      exact ⟨{ j with init := Init.avail, loans := t.loans }, by simp, hjt⟩
    · exact ⟨j, by simp [hzx], hjt⟩

end MosaicCore
