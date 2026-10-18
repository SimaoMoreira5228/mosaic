import MosaicCore.Proofs.StmtInv
import MosaicCore.Proofs.EnvJoin
import MosaicCore.Proofs.StmtLet
import MosaicCore.Proofs.ScalarEnv
import MosaicCore.Proofs.BorrowArgs
import MosaicCore.Proofs.ScalarAssign

namespace MosaicCore

theorem lookup_filter_keep {σ : AState} {x y : Var} {i : VarInfo}
    (hne : y ≠ x) (hl : (σ.filter fun (z, _) => z != x).lookup y = some i) :
    σ.lookup y = some i ∧ y ≠ x := by
  induction σ with
  | nil => simp [List.lookup] at hl
  | cons e rest ih =>
    obtain ⟨z, j⟩ := e
    by_cases hzx : z = x
    · subst hzx
      simp only [List.filter_cons, bne_self_eq_false, Bool.false_eq_true, ite_false] at hl
      obtain ⟨h1, h2⟩ := ih hl
      have hb : (y == z) = false := beq_false_of_ne h2
      exact ⟨by simpa [List.lookup, hb] using h1, h2⟩
    · have hp : (z != x) = true := by simpa using hzx
      simp only [List.filter_cons, hp, ite_true] at hl
      by_cases hyz : y = z
      · subst hyz
        simp only [List.lookup, beq_self_eq_true, ite_true, Option.some.injEq] at hl
        subst hl
        exact ⟨by simp [List.lookup], hne⟩
      · have hb : (y == z) = false := beq_false_of_ne hyz
        simp only [List.lookup, hb] at hl ⊢
        exact ih hl

theorem lookup_filter_of_ne {σ : AState} {x y : Var} {i : VarInfo}
    (hyx : y ≠ x) (hl : σ.lookup y = some i) :
    (σ.filter fun (z, _) => z != x).lookup y = some i := by
  induction σ with
  | nil => simp [List.lookup] at hl
  | cons e rest ih =>
    obtain ⟨z, j⟩ := e
    by_cases hyz : y = z
    · subst y
      have hji : j = i := by simpa [List.lookup] using hl
      subst hji
      have hzx : z ≠ x := hyx
      have hp : (z != x) = true := by simp [hzx]
      simp [List.lookup, hp]
    · have hb : (y == z) = false := beq_false_of_ne hyz
      simp only [List.lookup, hb, ite_false] at hl
      simp only [List.filter_cons]
      by_cases hzx : z = x
      · subst hzx
        simp only [bne_self_eq_false, Bool.false_eq_true, ite_false]
        simpa [List.lookup, hb] using ih hl
      · have hp : (z != x) = true := by simp [hzx]
        simp only [hp, ite_true, List.lookup, hb]
        exact ih hl

theorem joinStates_types : ∀ (a b c : AState), joinStates a b = .ok c →
    ∀ x i, a.lookup x = some i → ∃ j, c.lookup x = some j ∧ j.ty = i.ty
  | [], [], c, h => by
    simp [joinStates, pure, Except.pure] at h
    subst h
    intro x i hx
    simp [List.lookup] at hx
  | [], _ :: _, _, h => by simp [joinStates, throw, throwThe, MonadExceptOf.throw] at h
  | _ :: _, [], _, h => by simp [joinStates, throw, throwThe, MonadExceptOf.throw] at h
  | (x, ia) :: as, (y, ib) :: bs, c, h => by
    obtain ⟨hxy, i, rs, hi, hr, rfl⟩ := joinStates_inv h
    subst hxy
    intro z j hz
    simp only [List.lookup] at hz
    by_cases hzx : z = x
    · subst hzx
      simp only [beq_self_eq_true, ite_true, Option.some.injEq] at hz
      subst hz
      refine ⟨i, ?_, ?_⟩
      · simp [List.lookup]
      · have hji := joinInfo_inv hi
        rw [hji]
    · have hb : (z == x) = false := beq_false_of_ne hzx
      simp only [hb, ite_false] at hz
      obtain ⟨j', hj', hty⟩ := joinStates_types as bs rs hr z j hz
      refine ⟨j', ?_, hty⟩
      simp [List.lookup, hb, hj']

theorem exitVar_types {σ σ' : AState} {live : List Var} {ghost : List Loan} {x : Var}
    (h : exitVar σ live ghost x = .ok σ') :
    ∀ y i, σ.lookup y = some i → y ≠ x →
      ∃ j, σ'.lookup y = some j ∧ j.ty = i.ty := by
  obtain ⟨info, hl, hlin, hσ'⟩ := exitVar_inv h
  intro y i hy hyx
  refine ⟨i, ?_, rfl⟩
  rw [hσ']
  exact lookup_filter_of_ne hyx hy

mutual

theorem checkExpr_types (sigs : List Sig) :
    ∀ (e : Expr) (σ : AState) (live : List Var) (held : List Loan) (tr : Typed),
      checkExpr sigs σ live held e = .ok tr →
      ∀ x i, σ.lookup x = some i → ∃ j, tr.state.lookup x = some j ∧ j.ty = i.ty
  | .unit, σ, live, held, tr, h => by
    simp only [checkExpr, pure_ok] at h
    subst h
    intro x i hx
    exact ⟨i, hx, rfl⟩
  | .int _, σ, live, held, tr, h => by
    simp only [checkExpr, pure_ok] at h
    subst h
    intro x i hx
    exact ⟨i, hx, rfl⟩
  | .openResource, σ, live, held, tr, h => by
    simp only [checkExpr, pure_ok] at h
    subst h
    intro x i hx
    exact ⟨i, hx, rfl⟩
  | .borrow mode p, σ, live, held, tr, h => by
    obtain ⟨info, _, _, hfree, hst, _, _, hloans⟩ := borrow_inv sigs σ live held mode p tr h
    intro x i hx
    rw [hst]
    exact ⟨i, hx, rfl⟩
  | .copy p, σ, live, held, tr, h => by
    obtain ⟨info, _, _, hcopy, hty, hst⟩ := copy_inv sigs σ live held p tr h
    intro x i hx
    rw [hst]
    exact ⟨i, hx, rfl⟩
  | .move p, σ, live, held, tr, h => by
    obtain ⟨x0, i0, rfl, hl, hav, hty, hst⟩ := move_inv sigs σ live held p tr h
    intro y i hy
    rw [hst, update_lookup, hy]
    by_cases hyx : y = x0
    · subst hyx
      exact ⟨{ i with init := Init.moved, loans := [] }, by simp, rfl⟩
    · exact ⟨i, by simp [hyx], rfl⟩
  | .alloc inner, σ, live, held, tr, h => by
    obtain ⟨t, ht, hty, hst⟩ := alloc_inv sigs σ live held inner tr h
    intro x i hx
    rw [hst]
    exact checkExpr_types sigs inner σ live held t ht x i hx
  | .pair left right, σ, live, held, tr, h => by
    obtain ⟨a, b, ha, hb, hty, hst⟩ := pair_inv sigs σ live held left right tr h
    intro x i hx
    rw [hst]
    have h1 := checkExpr_types sigs left σ (live ++ right.vars) held a ha x i hx
    obtain ⟨j1, hj1, hty1⟩ := h1
    obtain ⟨j2, hj2, hty2⟩ := checkExpr_types sigs right a.state live _ b hb x j1 hj1
    exact ⟨j2, hj2, hty2.trans hty1⟩
  | .variant l r tag payload, σ, live, held, tr, h => by
    obtain ⟨t, ht, _, _, _, _, _, hst, _⟩ :=
      variant_inv sigs σ live held l r tag payload tr h
    intro x i hx
    rw [hst]
    exact checkExpr_types sigs payload σ live held t ht x i hx
  | .call callee args, σ, live, held, tr, h => by
    obtain ⟨sig, lists, σ', hsig, hres, hlen, hc, hst⟩ :=
      call_inv sigs σ live held callee args tr h
    intro x i hx
    rw [hst]
    exact checkArgs_types sigs args sig.params σ live held lists σ' hc x i hx

theorem checkArgs_types (sigs : List Sig) :
    ∀ (es : List Expr) (tys : List Ty) (σ : AState) (live : List Var) (held : List Loan)
      (lists : List (List Loan)) (σ' : AState),
      checkArgs sigs σ live held es tys = .ok (lists, σ') →
      ∀ x i, σ.lookup x = some i → ∃ j, σ'.lookup x = some j ∧ j.ty = i.ty
  | [], [], σ, live, held, lists, σ', h => by
    simp [checkArgs, pure, Except.pure] at h
    obtain ⟨rfl, rfl⟩ := h
    intro x i hx
    exact ⟨i, hx, rfl⟩
  | e :: es, t :: ts, σ, live, held, lists, σ', h => by
    rcases args_inv sigs σ live held (e :: es) (t :: ts) lists σ' h with
      ⟨hes, _⟩ | ⟨e0, es0, t0, ts0, a, lists', σ2, hes, hts, ha, hty, hr, hσ⟩
    · simp at hes
    · obtain ⟨rfl, rfl⟩ := List.cons.inj hes
      obtain ⟨rfl, rfl⟩ := List.cons.inj hts
      subst hσ
      intro x i hx
      obtain ⟨j1, hj1, hty1⟩ :=
        checkExpr_types sigs e σ (live ++ Expr.listVars es) held a ha x i hx
      obtain ⟨j2, hj2, hty2⟩ := checkArgs_types sigs es ts a.state live
        (unionLoans held a.loans) lists' σ' hr x j1 hj1
      exact ⟨j2, hj2, hty2.trans hty1⟩
  | [], _ :: _, σ, live, held, lists, σ', h => by
    simp [checkArgs, throw, throwThe, MonadExceptOf.throw] at h
  | _ :: _, [], σ, live, held, lists, σ', h => by
    simp [checkArgs, throw, throwThe, MonadExceptOf.throw] at h

end

theorem checkAssign_types (sigs : List Sig) :
    ∀ (σ σ' : AState) (live : List Var) (target : Place) (value : Expr),
      checkAssign sigs σ live target value = .ok σ' →
      ∀ x i, σ.lookup x = some i → ∃ j, σ'.lookup x = some j ∧ j.ty = i.ty
  | σ, σ', live, target, value, h => by
    cases target with
    | var t =>
      obtain ⟨tr, ti, ht, hlk, hty, _, hres⟩ := assign_var_full h
      intro x i hx
      have hve := checkExpr_types sigs value σ (t :: live) [] tr ht
      obtain ⟨j1, hj1, hty1⟩ := hve x i hx
      rw [hres, update_lookup, hj1]
      by_cases hxt : x = t
      · subst hxt
        exact ⟨{ j1 with init := Init.avail, loans := loansFor ti.ty tr.loans },
          by simp, by simpa [hty] using hty1⟩
      · exact ⟨j1, by simp [hxt], hty1⟩
    | fst q =>
      obtain ⟨tr, info, ht, _, hty, _, hlin, hstate⟩ :=
        assign_place_inv (by intro y hy; cases hy) h
      intro x i hx
      have hve := checkExpr_types sigs value σ ((Place.fst q).root :: live) [] tr ht
      -- root = q.root; use rfl? 
      obtain ⟨j1, hj1, hty1⟩ := hve x i hx
      rcases hstate with rfl | ⟨L, rfl⟩
      · exact ⟨j1, hj1, hty1⟩
      · rw [update_lookup, hj1]
        by_cases hxt : x = info.root
        · subst hxt
          exact ⟨{ j1 with loans := L j1 }, by simp, hty1⟩
        · exact ⟨j1, by simp [hxt], hty1⟩
    | snd q =>
      obtain ⟨tr, info, ht, _, hty, _, hlin, hstate⟩ :=
        assign_place_inv (by intro y hy; cases hy) h
      intro x i hx
      have hve := checkExpr_types sigs value σ ((Place.snd q).root :: live) [] tr ht
      obtain ⟨j1, hj1, hty1⟩ := hve x i hx
      rcases hstate with rfl | ⟨L, rfl⟩
      · exact ⟨j1, hj1, hty1⟩
      · rw [update_lookup, hj1]
        by_cases hxt : x = info.root
        · subst hxt
          exact ⟨{ j1 with loans := L j1 }, by simp, hty1⟩
        · exact ⟨j1, by simp [hxt], hty1⟩
    | deref q =>
      obtain ⟨tr, info, ht, _, hty, _, hlin, hstate⟩ :=
        assign_place_inv (by intro y hy; cases hy) h
      intro x i hx
      have hve := checkExpr_types sigs value σ ((Place.deref q).root :: live) [] tr ht
      obtain ⟨j1, hj1, hty1⟩ := hve x i hx
      rcases hstate with rfl | ⟨L, rfl⟩
      · exact ⟨j1, hj1, hty1⟩
      · rw [update_lookup, hj1]
        by_cases hxt : x = info.root
        · subst hxt
          exact ⟨{ j1 with loans := L j1 }, by simp, hty1⟩
        · exact ⟨j1, by simp [hxt], hty1⟩

theorem checkStmt_types (sigs : List Sig) :
    ∀ (s : Stmt) (σ : AState) (live : List Var) (σ' : AState),
      checkStmt sigs σ live s = .ok σ' →
      ∀ x i, σ.lookup x = some i → ∃ j, σ'.lookup x = some j ∧ j.ty = i.ty
  | .skip, σ, live, σ', h => by
    unfold checkStmt at h
    have hσ : σ' = σ := (pure_ok.mp h.symm)
    subst hσ
    intro x i hx
    exact ⟨i, hx, rfl⟩
  | .seq a b, σ, live, σ', h => by
    obtain ⟨σ1, h1, h2⟩ := seq_inv h
    intro x i hx
    obtain ⟨j1, hj1, hty1⟩ := checkStmt_types sigs a σ _ σ1 h1 x i hx
    obtain ⟨j2, hj2, hty2⟩ := checkStmt_types sigs b σ1 live σ' h2 x j1 hj1
    exact ⟨j2, hj2, hty2.trans hty1⟩
  | .letIn t init body, σ, live, σ', h => by
    obtain ⟨hnone, tr, ht, σ1, hb, hex⟩ := letIn_inv h
    intro x i hx
    have hxnot : x ≠ t := by
      intro e
      subst e
      exact (lookup_none_not_mem (σ := σ) (by simpa using hnone)) (key_of_lookup _ _ _ hx)
    obtain ⟨j1, hj1, hty1⟩ :=
      checkExpr_types sigs init σ (body.vars ++ live) [] tr ht x i hx
    have hlook : ((t, (⟨tr.ty, Init.avail, loansFor tr.ty tr.loans⟩ : VarInfo)) ::
        tr.state).lookup x = some j1 := by
      rw [lookup_cons_ne t x _ _ hxnot]
      exact hj1
    obtain ⟨j2, hj2, hty2⟩ :=
      checkStmt_types sigs body ((t, (⟨tr.ty, Init.avail, loansFor tr.ty tr.loans⟩ : VarInfo)) ::
        tr.state) live σ1 hb x j1 hlook
    obtain ⟨info, hl, _, hσ'⟩ := exitVar_inv hex
    refine ⟨j2, ?_, hty2.trans hty1⟩
    rw [hσ']
    exact lookup_filter_of_ne hxnot hj2
  | .assign target value, σ, live, σ', h => by
    have h' : checkAssign sigs σ live target value = .ok σ' := by
      unfold checkStmt at h; exact h
    exact checkAssign_types sigs σ σ' live target value h'
  | .cond test t e, σ, live, σ', h => by
    obtain ⟨info, a, b, _, _, _, hta, htb, hj⟩ := cond_inv h
    intro x i hx
    obtain ⟨ja, hja, htya⟩ := checkStmt_types sigs t σ live a hta x i hx
    obtain ⟨jb, hjb, htyb⟩ := joinStates_types a b σ' hj x ja hja
    exact ⟨jb, hjb, htyb.trans htya⟩
  | .matchEnum x0 y lt z rt, σ, live, σ', h => by
    obtain ⟨i0, lty, rty, σL, a, σR, b, hxi, hity, hinit, _, _, _, hy, hz, _,
      hL, hA, hR, hB, hj⟩ := matchEnum_inv h
    intro x i hx
    have hσx : (σ.update x0 fun j => { j with init := Init.moved, loans := [] }).lookup x =
        some (if x = x0 then { i with init := Init.moved, loans := [] } else i) := by
      rw [update_lookup, hx]
      by_cases h : x = x0 <;> simp [h]
    have hxneq : x ≠ y := by
      intro e
      subst e
      exact (lookup_none_not_mem (by simpa using hy)) (key_of_lookup _ _ _ hx)
    have hxneq2 : x ≠ z := by
      intro e
      subst e
      exact (lookup_none_not_mem (by simpa using hz)) (key_of_lookup _ _ _ hx)
    have hupd : (σ.update x0 fun j => { j with init := Init.moved, loans := [] }).lookup x =
        (σ.lookup x).map fun j =>
          if x = x0 then { j with init := Init.moved, loans := [] } else j :=
      update_lookup σ x0 _ x
    rw [hx] at hupd
    obtain ⟨j1, hj1, hty1⟩ :
        ∃ j, (σ.update x0 fun j => { j with init := Init.moved, loans := [] }).lookup x = some j ∧
          j.ty = i.ty := by
      rw [hupd]
      by_cases hxx : x = x0
      · subst hxx
        refine ⟨{ i with init := Init.moved, loans := [] }, ?_, rfl⟩
        simp
      · refine ⟨i, ?_, rfl⟩
        simp [hxx]
    have hlookbody : ((y, (⟨lty, Init.avail, []⟩ : VarInfo)) ::
        σ.update x0 fun j => { j with init := Init.moved, loans := [] }).lookup x = some j1 := by
      rw [lookup_cons_ne y x _ _ hxneq]
      exact hj1
    obtain ⟨jL, hjL, htyL⟩ :=
      checkStmt_types sigs lt ((y, (⟨lty, Init.avail, []⟩ : VarInfo)) ::
        σ.update x0 fun j => { j with init := Init.moved, loans := [] }) live σL hL
        x j1 hlookbody
    obtain ⟨jA, hjA, htyA⟩ := exitVar_types hA x jL hjL hxneq
    obtain ⟨jB, hjB, htyB⟩ := joinStates_types a b σ' hj x jA hjA
    exact ⟨jB, hjB, htyB.trans (htyA.trans (htyL.trans hty1))⟩
  | .tryEnum x0 okVar body, σ, live, σ', h => by
    obtain ⟨i0, okTy, errTy, σb, hxi, hity, hinit, _, hok, _, hb, hex⟩ := tryEnum_inv h
    intro x i hx
    have hxneq : x ≠ okVar := by
      intro e
      subst e
      exact (lookup_none_not_mem (by simpa using hok)) (key_of_lookup _ _ _ hx)
    have hupd : (σ.update x0 fun j => { j with init := Init.moved, loans := [] }).lookup x =
        (σ.lookup x).map fun j =>
          if x = x0 then { j with init := Init.moved, loans := [] } else j :=
      update_lookup σ x0 _ x
    rw [hx] at hupd
    obtain ⟨j1, hj1, hty1⟩ :
        ∃ j, (σ.update x0 fun j => { j with init := Init.moved, loans := [] }).lookup x = some j ∧
          j.ty = i.ty := by
      rw [hupd]
      by_cases hxx : x = x0
      · subst hxx
        refine ⟨{ i with init := Init.moved, loans := [] }, ?_, rfl⟩
        simp
      · refine ⟨i, ?_, rfl⟩
        simp [hxx]
    have hlookbody : ((okVar, (⟨okTy, Init.avail, []⟩ : VarInfo)) ::
        σ.update x0 fun j => { j with init := Init.moved, loans := [] }).lookup x = some j1 := by
      rw [lookup_cons_ne okVar x _ _ hxneq]
      exact hj1
    obtain ⟨j2, hj2, hty2⟩ :=
      checkStmt_types sigs body ((okVar, (⟨okTy, Init.avail, []⟩ : VarInfo)) ::
        σ.update x0 fun j => { j with init := Init.moved, loans := [] }) live σb hb x j1 hlookbody
    obtain ⟨j3, hj3, hty3⟩ := exitVar_types hex x j2 hj2 hxneq
    exact ⟨j3, hj3, hty3.trans (hty2.trans hty1)⟩
  | .whileLoop test body, σ, live, σ', h => by
    obtain ⟨hσ', _, _, _, _, _, _, _, _⟩ := whileLoop_inv h
    intro x i hx
    rw [hσ']
    exact ⟨i, hx, rfl⟩
  | .deferIn cleanup body, σ, live, σ', h => by
    obtain ⟨σ1, σ2, _, h1, _, h2, hσ2⟩ := deferIn_inv h
    intro x i hx
    rw [hσ2, of_decide_eq_true h2, of_decide_eq_true h1]
    exact ⟨i, hx, rfl⟩
  | .errDeferIn cleanup body, σ, live, σ', h => by
    obtain ⟨σ1, σ2, _, h1, _, h2, hσ2⟩ := errDeferIn_inv h
    intro x i hx
    rw [hσ2, of_decide_eq_true h2, of_decide_eq_true h1]
    exact ⟨i, hx, rfl⟩
  | .repeatN n body, σ, live, σ', h => by
    induction n generalizing σ σ' with
    | zero => rw [repeat_zero_inv h]; intro x i hx; exact ⟨i, hx, rfl⟩
    | succ n ih =>
      obtain ⟨σ1, hb, hr⟩ := repeat_succ_inv h
      intro x i hx
      obtain ⟨j1, hj1, hty1⟩ := checkStmt_types sigs body σ _ σ1 hb x i hx
      obtain ⟨j2, hj2, hty2⟩ := ih σ1 σ' hr x j1 hj1
      exact ⟨j2, hj2, hty2.trans hty1⟩
  | .consume target, σ, live, σ', h => by
    obtain ⟨x0, i0, rfl, hl, hav, hlin, hσ'⟩ := consume_inv h
    intro x i hx
    rw [hσ', update_lookup, hx]
    by_cases hxx : x = x0
    · subst hxx
      exact ⟨{ i with init := Init.moved, loans := [] }, by simp, rfl⟩
    · exact ⟨i, by simp [hxx], rfl⟩
  | .ret value, σ, live, σ', h => by
    unfold checkStmt at h
    simp [throw, throwThe, MonadExceptOf.throw] at h

end MosaicCore
