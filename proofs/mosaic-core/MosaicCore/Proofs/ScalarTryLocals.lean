import MosaicCore.Proofs.ScalarTryStmt

namespace MosaicCore

theorem step_ret_e (sigs : List Sig) (c : Config) (rest : List Task) (e : Expr) (v : Val)
    (hev : evalExpr sigs (c.withKs rest) [] [] e = some ⟨v, c.mem, c.next, []⟩) :
    step sigs (c.withKs (Task.run (.ret e) :: rest)) =
      some ({ c with result := some v }.withKs rest) := by
  have hev' := hev
  simp only [Config.withKs] at hev'
  simp [step, stepStmt, Config.withKs, hev']

theorem run_ret_e (sigs : List Sig) {E : List Var} {σ : AState} (e : Expr) (r : Typed)
    (c : Config) (rest : List Task) (hsc : e.scalarTry E = true)
    (hcheck : checkExpr sigs σ [] [] e = .ok r)
    (hext : r.loans.all Loan.isExternal = true) (hI : SInvE σ e.vars c)
    (hres : (c.result.map Val.refs).getD [] = [])
    (hE : ∀ y i, σ.lookup y = some i → i.ty = Ty.enum Ty.int Ty.int → y ∈ E)
    (hrest : ∀ y ∈ rest.flatMap Task.vars, y ∈ ([] : List Var)) :
    (∃ k : Int, Reaches sigs (c.withKs (Task.run (.ret e) :: rest))
        ({ c with result := some (Val.int k) }.withKs rest) ∧
      SInvE σ [] ({ c with result := some (Val.int k) }.withKs rest)) ∨
    (∃ (tag : Bool) (p : Int), Reaches sigs (c.withKs (Task.run (.ret e) :: rest))
        ({ c with result := some (Val.variant tag (Val.int p)) }.withKs rest) ∧
      SInvE σ [] ({ c with result := some (Val.variant tag (Val.int p)) }.withKs rest)) := by
  have heval := scalar_eval_e sigs (E := E) (c := c.withKs rest) (live := []) (held := [])
    hres hE [] e r hsc (by simpa using hI.withKs rest) (by
      intro y hy
      change y ∈ rest.flatMap Task.vars ++ [] at hy
      simp only [List.append_nil, List.mem_flatMap] at hy
      obtain ⟨t, ht, hyt⟩ := hy
      have hmem := hrest y (List.mem_flatMap.mpr ⟨t, ht, hyt⟩)
      simp at hmem) hcheck
  have hst := heval.state
  obtain ⟨v, hev, hsv⟩ := heval.value
  have hev' : evalExpr sigs (c.withKs rest) [] [] e = some ⟨v, c.mem, c.next, []⟩ := by
    simpa using hev
  have hsingle := step_ret_e sigs c rest e v hev'
  have hIempty : SInvE σ [] c := hI.mono (fun y hy => by simp at hy)
  rcases hsv with ⟨hty, k, rfl⟩ | ⟨m, r, hty, rfl, hc⟩ | ⟨hty, tag, p, rfl⟩
  · refine Or.inl ⟨k, Reaches.single hsingle, ?_⟩
    exact SInvE.withConfig (c := c)
      (c' := ({ c with result := some (Val.int k) }.withKs rest)) hIempty rfl rfl rfl
  · exfalso
    obtain ⟨_, l, hl, _, z, _, hz, _, _, _⟩ := hc (m, r) (by simp)
    have hfalse := List.all_eq_true.mp hext l hl
    simp [Loan.isExternal, hz] at hfalse
  · refine Or.inr ⟨tag, p, Reaches.single hsingle, ?_⟩
    exact SInvE.withConfig (c := c)
      (c' := ({ c with result := some (Val.variant tag (Val.int p)) }.withKs rest))
      hIempty rfl rfl rfl

theorem run_locals_e (sigs : List Sig) (later : List Var) (K : Stmt)
    (hK : ∀ y ∈ K.vars, y ∈ later) :
    ∀ (ls : List (Var × Expr)) (E0 : List Var) (σ σ1 : AState) (c : Config),
      bindLocals sigs later ls σ = .ok σ1 →
      localsScalarTry E0 ls = true →
      SInvE σ ((ls.flatMap fun p => p.2.vars) ++ later) c →
      (c.result.map Val.refs).getD [] = [] →
      DefersInv σ c.defers →
      (∀ y i, σ.lookup y = some i → i.ty = Ty.enum Ty.int Ty.int → y ∈ E0) →
      ∃ cK, Reaches sigs
          (c.withKs (Task.run (ls.foldr (fun (x, e) acc => Stmt.letIn x e acc) K) ::
            exitsOf c.env)) (cK.withKs (Task.run K :: exitsOf cK.env)) ∧
        SInvE σ1 later cK ∧ DefersInv σ1 cK.defers ∧ cK.result = c.result ∧
        cK.defers = c.defers ∧
        (∀ y i, σ1.lookup y = some i → i.ty = Ty.enum Ty.int Ty.int →
          y ∈ E0 ++ localsEnumVars ls)
  | [], E0, σ, σ1, c, h, _, hI, _, hdef, hE => by
    simp only [bindLocals, pure_ok] at h
    subst h
    have hI' : SInvE σ later c := by simpa using hI
    refine ⟨c, Reaches.refl _, hI', hdef, rfl, rfl, ?_⟩
    simpa [localsEnumVars] using hE
  | (x, e) :: rest, E0, σ, σ1, c, h, hs, hI, hres, hdef, hE => by
    unfold bindLocals at h
    simp only [Except.bind_eq_ok', require_ok] at h
    obtain ⟨_, hnone, t, ht, hrest⟩ := h
    simp only [localsScalarTry, Bool.and_eq_true] at hs
    obtain ⟨hInitSc, hrestSc⟩ := hs
    let E1 : List Var := if e.variantLike then x :: E0 else E0
    have hrestSc' : localsScalarTry E1 rest = true := by simpa [E1] using hrestSc
    have hxσ : x ∉ σ.map Prod.fst := lookup_none_not_mem (by simpa using hnone)
    have hvars : ∀ y ∈ e.vars, y ∈ ((x, e) :: rest).flatMap (fun p => p.2.vars) ++ later :=
      fun y hy => by simp [hy]
    let body : Stmt := rest.foldr (fun (x, e) acc => Stmt.letIn x e acc) K
    have heval := scalar_eval_e sigs (E := E0) (c := c.withKs (Task.run body :: exitsOf c.env))
      (held := []) (live := rest.flatMap (fun p => p.2.vars) ++ later) hres hE [] e t hInitSc
      ((hI.withKs _).mono (by
        intro y hy
        simp only [List.mem_append] at hy
        rcases hy with hy | hy
        · exact hvars y hy
        · simp only [List.flatMap_cons, List.mem_append] at hy ⊢
          rcases hy with hy | hy
          · exact Or.inl (Or.inr hy)
          · exact Or.inr hy))
      (by
        intro y hy
        change y ∈ (Task.run body :: exitsOf c.env).flatMap Task.vars ++ [] at hy
        simp only [List.append_nil, List.flatMap_cons, Task.vars, List.mem_append] at hy
        rcases hy with hy | hy
        · have hv := locals_body_vars rest K hy
          simp only [List.mem_append] at hv
          rcases hv with hv | hv
          · exact List.mem_append.mpr (Or.inl hv)
          · exact List.mem_append.mpr (Or.inr (hK y hv))
        · obtain ⟨task, ht', hyt⟩ := List.mem_flatMap.mp hy
          obtain ⟨p, _, rfl⟩ := List.mem_map.mp ht'
          simp [Task.vars] at hyt) ht
    have hst := heval.state
    have hshape := heval.shape
    obtain ⟨v, hev, hsv⟩ := heval.value
    rw [hst] at hrest
    have s1 := step_run_let sigs c (exitsOf c.env) x e body v hev
    let entry : VarInfo := ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩
    let c1 : Config := (c.withMN (c.mem.set c.next (some v)) (c.next + 1)).withEnv
      ((x, c.next) :: c.env)
    have hxe : x ∉ c.env.map Prod.fst := hI.keys_fresh hxσ
    have hpush : SInvE ((x, entry) :: σ) ((rest.flatMap fun p => p.2.vars) ++ later) c1 := by
      refine SInvE.push (c := c) (c1 := c1) (v := v) hI hxσ entry rfl rfl rfl rfl ?_ ?_
      · rcases hsv with ⟨hty, k, rfl⟩ | ⟨m, r, hty, rfl, hc⟩ | ⟨hty, tag, p, rfl⟩
        · exact Or.inl ⟨hty, k, rfl⟩
        · refine Or.inr (Or.inr ⟨m, r, hty, rfl, ?_⟩)
          have hl : loansFor t.ty t.loans = t.loans := by
            rw [hty]
            cases m <;> simp [loansFor, Ty.hasBorrow, Mode.refTy]
          change CoverT c1 ((x, entry) :: σ) [(m, r)] (loansFor t.ty t.loans)
          rw [hl]
          apply hc.of_lookup
          · intro z b hz
            have hzx : z ≠ x := fun e' => hxe (e' ▸ key_of_lookup _ _ _ hz)
            show List.lookup z ((x, c.next) :: c.env) = some b
            rw [lookup_cons_ne x z _ _ hzx]
            exact hz
          · intro z j hz
            have hzx : z ≠ x := fun e' => hxσ (e' ▸ key_of_lookup _ _ _ hz)
            rw [lookup_cons_ne x z _ _ hzx]
            exact hz
        · exact Or.inr (Or.inl ⟨hty, tag, p, rfl⟩)
      · intro y hy
        exact Or.inr (by simp [hy])
    have hdef1 : DefersInv ((x, entry) :: σ) c1.defers := by
      change DefersInv ((x, entry) :: σ) c.defers
      apply hdef.transfer
      intro y j hy
      have hyx : y ≠ x := fun e' => hxσ (e' ▸ key_of_lookup _ _ _ hy)
      refine ⟨j, ?_, rfl⟩
      rw [lookup_cons_ne x y _ _ hyx]
      exact hy
    have hE1 : ∀ y i, ((x, entry) :: σ).lookup y = some i →
        i.ty = Ty.enum Ty.int Ty.int → y ∈ E1 := by
      intro y j hy htye
      by_cases hvarlike : e.variantLike = true
      · have hEeq : E1 = x :: E0 := by simp [E1, hvarlike]
        rw [hEeq]
        by_cases hyx : y = x
        · subst y
          exact List.mem_cons.mpr (Or.inl rfl)
        · rw [lookup_cons_ne x y _ _ hyx] at hy
          exact List.mem_cons.mpr (Or.inr (hE y j hy htye))
      · have hvarlikeF : e.variantLike = false := by
          cases hv : e.variantLike with
          | false => rfl
          | true => exact absurd hv hvarlike
        have hEeq : E1 = E0 := by simp [E1, hvarlikeF]
        rw [hEeq]
        by_cases hyx : y = x
        · subst y
          simp only [List.lookup, beq_self_eq_true, ite_true, Option.some.injEq] at hy
          subst hy
          have htEnum : t.ty = Ty.enum Ty.int Ty.int := htye
          have := hshape htEnum
          rw [hvarlikeF] at this
          cases this
        · rw [lookup_cons_ne x y _ _ hyx] at hy
          exact hE y j hy htye
    have hres1 : (c1.result.map Val.refs).getD [] = [] := by simpa [c1] using hres
    obtain ⟨cK, hr, hIK, hdefK, hresK, hdeK, hEK⟩ :=
      run_locals_e sigs later K hK rest E1 ((x, entry) :: σ) σ1 c1 hrest hrestSc'
        hpush hres1 hdef1 hE1
    have hresOut : cK.result = c.result := by rw [hresK]; rfl
    have hdeOut : cK.defers = c.defers := by rw [hdeK]; rfl
    have hEOut : ∀ y i, σ1.lookup y = some i → i.ty = Ty.enum Ty.int Ty.int →
        y ∈ E0 ++ localsEnumVars ((x, e) :: rest) := by
      intro y j hy htye
      have hyE := hEK y j hy htye
      by_cases hvarlike : e.variantLike = true
      · have hEeq : E1 = x :: E0 := by simp [E1, hvarlike]
        rw [hEeq] at hyE
        have hgoal : y ∈ E0 ++ (x :: localsEnumVars rest) := by
          simp only [List.mem_append, List.mem_cons] at hyE ⊢
          rcases hyE with (rfl | hyE0) | hyRest
          · exact Or.inr (Or.inl rfl)
          · exact Or.inl hyE0
          · exact Or.inr (Or.inr hyRest)
        simpa [localsEnumVars, hvarlike] using hgoal
      · have hvarlikeF : e.variantLike = false := by
          cases hv : e.variantLike with
          | false => rfl
          | true => exact absurd hv hvarlike
        have hEeq : E1 = E0 := by simp [E1, hvarlikeF]
        rw [hEeq] at hyE
        simpa [localsEnumVars, hvarlikeF] using hyE
    exact ⟨cK, Reaches.step s1 hr, hIK, hdefK, hresOut, hdeOut, hEOut⟩

end MosaicCore
